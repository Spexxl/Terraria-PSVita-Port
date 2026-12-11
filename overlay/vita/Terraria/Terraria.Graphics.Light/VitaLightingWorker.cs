using System;
using System.IO;
using System.Threading;
using Microsoft.Xna.Framework;
using ReLogic.Threading;
using Terraria.Graphics.Capture;

namespace Terraria.Graphics.Light;

// Owned by VitaLaunch and used from the gameplay thread only. Each dispatch
// finishes before its caller can change any shared inputs or publish results.
internal sealed class VitaLightingWorker : IDisposable
{
	private static Thread _owner;
	private static VitaLightingWorker _worker;
	// The full-size Vita Color map has 11,067 cells. Keep smaller maps
	// serial so that the events are amortized across both axes.
	private const int MinimumLines = 32;
	private const int MinimumCells = 8192;
	internal static bool Verify { get; private set; }

	private readonly AutoResetEvent _ready = new AutoResetEvent(false);
	private readonly AutoResetEvent _done = new AutoResetEvent(false);
	private readonly Thread _thread;
	private ParallelForAction _action;
	private object _context;
	private int _middle;
	private int _end;
	private Exception _error;
	private bool _stop;
	private int _jobs;

	internal static void StartSession()
	{
		_owner = Thread.CurrentThread;
		Verify = File.Exists(VitaLaunch.DataPath + "/verify-parallel-light");
	}

	internal static void EndSession()
	{
		Verify = false;
		_worker?.Dispose();
		_worker = null;
		_owner = null;
	}

	internal static bool CanDispatch(int width, int height)
	{
		return width >= MinimumLines && height >= MinimumLines
			&& (long)width * height >= MinimumCells && Lighting.Mode == LightMode.Color
			&& Thread.CurrentThread == _owner
			&& FastParallel.ForceTasksOnCallingThread && Main.netMode == 0 && !Main.gameMenu
			&& !WorldGen.isGeneratingOrLoadingWorld && !WorldGen.generatingWorld
			&& !CaptureManager.Instance.IsCapturing;
	}

	internal static void Split(int start, int end, ParallelForAction action, object context)
	{
		if (_worker == null)
		{
			_worker = new VitaLightingWorker();
		}
		_worker.Dispatch(start, end, action, context);
	}

	internal static unsafe void CheckColor(Vector3 expected, Vector3 actual, string mode, int cell)
	{
		if (*(uint*)&expected.X != *(uint*)&actual.X || *(uint*)&expected.Y != *(uint*)&actual.Y
			|| *(uint*)&expected.Z != *(uint*)&actual.Z)
		{
			throw new InvalidOperationException($"Parallel propagation mismatch mode={mode} cell={cell}");
		}
	}

	private VitaLightingWorker()
	{
		try
		{
			_thread = new Thread(Run, 256 * 1024) { IsBackground = true, Name = "Vita lighting" };
			_thread.Start();
		}
		catch
		{
			_ready.Dispose();
			_done.Dispose();
			throw;
		}
		Console.WriteLine("Vita: light worker started");
	}

	private void Dispatch(int start, int end, ParallelForAction action, object context)
	{
		_middle = start + (end - start) / 2;
		_end = end;
		_action = action;
		_context = context;
		_error = null;
		_ready.Set();
		try
		{
			action(start, _middle, context);
		}
		finally
		{
			_done.WaitOne();
			_action = null;
			_context = null;
		}
		if (_error != null)
		{
			throw new InvalidOperationException("Vita lighting worker failed", _error);
		}
		_jobs++;
	}

	private void Run()
	{
		while (true)
		{
			_ready.WaitOne();
			if (_stop)
			{
				return;
			}
			try
			{
				_action(_middle, _end, _context);
			}
			catch (Exception error)
			{
				_error = error;
			}
			finally
			{
				_done.Set();
			}
		}
	}

	public void Dispose()
	{
		// EndSession runs on the owner after the game loop. No dispatch can
		// still be in flight. Publish the stop, join, then release the events.
		_stop = true;
		_ready.Set();
		_thread.Join();
		_done.Dispose();
		_ready.Dispose();
		Console.WriteLine($"Vita: light worker closed jobs={_jobs}");
	}
}
