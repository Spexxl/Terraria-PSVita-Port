using System;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;
using Terraria.GameContent;
using Terraria.GameContent.UI.ResourceSets;

namespace Terraria;

internal sealed class VitaHudCache : INeedRenderTargetContent
{
    internal static readonly VitaHudCache Instance = new VitaHudCache();

    private readonly Panel[] _panels = { new Panel(), new Panel(), new Panel() };
    private readonly Texture2D[] _hotbarFrames = new Texture2D[3];
    private readonly Rectangle[] _hotbarSources = new Rectangle[3];
    private RenderTarget2D _hotbarAtlas;
    private bool _hotbarRequested;
    private bool _usedInWorld;
    private bool _renderTargetFailed;

    public bool IsReady => !_renderTargetFailed;

    internal bool TryDrawHotbarFrame(SpriteBatch batch, Texture2D texture, Vector2 position, Color color, float scale)
    {
        if (_renderTargetFailed)
            return false;

        if (_hotbarAtlas != null && !_hotbarAtlas.IsDisposed && !_hotbarAtlas.IsContentLost)
        {
            for (int i = 0; i < _hotbarFrames.Length; i++)
            {
                if (_hotbarFrames[i] == texture)
                {
                    batch.Draw(_hotbarAtlas, position, _hotbarSources[i], color, 0f, Vector2.Zero, scale, SpriteEffects.None, 0f);
                    return true;
                }
            }
        }
        _hotbarRequested = true;
        return false;
    }

    internal bool TryDrawPanel(int index, in ResourceDrawSettings settings, int variation, SpriteBatch batch, ref bool hovered)
    {
        return !_renderTargetFailed && _panels[index].TryDraw(settings, variation, batch, ref hovered);
    }

    public void PrepareRenderTarget(GraphicsDevice device, SpriteBatch batch)
    {
        if (Main.gameMenu)
        {
            if (_usedInWorld)
                Reset();
            return;
        }

        _usedInWorld = true;
        if (_renderTargetFailed)
            return;

        try
        {
            if (_hotbarRequested)
            {
                _hotbarRequested = false;
                PrepareHotbarAtlas(device, batch);
            }
            foreach (Panel panel in _panels)
                panel.Prepare(device, batch);
        }
        catch (Exception e)
        {
            // HUD sprites have a direct drawing path if the device cannot allocate a cache.
            Reset();
            _renderTargetFailed = true;
            TimeLogger.DrawException(e);
        }
    }

    public void Reset()
    {
        _hotbarAtlas?.Dispose();
        _hotbarAtlas = null;
        Array.Clear(_hotbarFrames, 0, _hotbarFrames.Length);
        foreach (Panel panel in _panels)
            panel.Reset();
        _hotbarRequested = false;
        _usedInWorld = false;
        _renderTargetFailed = false;
    }

    private void PrepareHotbarAtlas(GraphicsDevice device, SpriteBatch batch)
    {
        if (!TextureAssets.InventoryBack.IsLoaded || !TextureAssets.InventoryBack14.IsLoaded
            || !TextureAssets.InventoryBack20.IsLoaded)
            return;

        Texture2D normal = TextureAssets.InventoryBack.Value;
        Texture2D selected = TextureAssets.InventoryBack14.Value;
        Texture2D assigned = TextureAssets.InventoryBack20.Value;
        if (_hotbarAtlas != null && !_hotbarAtlas.IsDisposed && !_hotbarAtlas.IsContentLost
            && _hotbarFrames[0] == normal && _hotbarFrames[1] == selected && _hotbarFrames[2] == assigned)
            return;

        _hotbarAtlas?.Dispose();
        _hotbarAtlas = null;
        _hotbarFrames[0] = normal;
        _hotbarFrames[1] = selected;
        _hotbarFrames[2] = assigned;

        int width = 0;
        int height = 0;
        for (int i = 0; i < _hotbarFrames.Length; i++)
        {
            Texture2D frame = _hotbarFrames[i];
            _hotbarSources[i] = new Rectangle(width + 1, 1, frame.Width, frame.Height);
            width += frame.Width + 2;
            height = Math.Max(height, frame.Height + 2);
        }
        if (width > 512 || height > 128)
            return;

        _hotbarAtlas = CreateTarget(device, width, height);
        device.SetRenderTarget(_hotbarAtlas);
        try
        {
            device.Clear(Color.Transparent);
            batch.Begin(SpriteSortMode.Deferred, BlendState.Opaque, SamplerState.PointClamp, null, null, null);
            try
            {
                for (int i = 0; i < _hotbarFrames.Length; i++)
                    DrawWithClampedBorder(batch, _hotbarFrames[i], _hotbarSources[i]);
            }
            finally
            {
                batch.End();
            }
        }
        finally
        {
            device.SetRenderTarget(null);
        }
    }

    private static void DrawWithClampedBorder(SpriteBatch batch, Texture2D texture, Rectangle inner)
    {
        // Copy the edge texels so linear sampling of scaled slots matches the original
        // texture's clamp behavior and never blends with the neighboring slot frame.
        for (int y = -1; y <= 1; y++)
        {
            int sourceY = y < 1 ? 0 : inner.Height - 1;
            int height = y == 0 ? inner.Height : 1;
            int destY = y < 1 ? inner.Y + y : inner.Bottom;
            for (int x = -1; x <= 1; x++)
            {
                int sourceX = x < 1 ? 0 : inner.Width - 1;
                int width = x == 0 ? inner.Width : 1;
                int destX = x < 1 ? inner.X + x : inner.Right;
                batch.Draw(texture, new Rectangle(destX, destY, width, height),
                    new Rectangle(sourceX, sourceY, width, height), Color.White);
            }
        }
    }

    private static RenderTarget2D CreateTarget(GraphicsDevice device, int width, int height)
    {
        return new RenderTarget2D(device, width, height, false, SurfaceFormat.Color, DepthFormat.None, 0, RenderTargetUsage.DiscardContents);
    }

    private sealed class Panel
    {
        private struct Element
        {
            internal Texture2D Texture;
            internal Rectangle Source;
            internal Rectangle Hover;
            internal Vector2 Position;
            internal Vector2 Origin;
        }

        private readonly Element[] _elements = new Element[22];
        private ResourceDrawSettings.TextureGetter _textureGetter;
        private Vector2 _anchor;
        private float _uiScale;
        private int _count;
        private int _offset;
        private int _variation;
        private Rectangle _bounds;
        private Rectangle _hoverBounds;
        private RenderTarget2D _target;
        private bool _pending;
        private bool _ready;

        internal bool TryDraw(in ResourceDrawSettings settings, int variation, SpriteBatch batch, ref bool hovered)
        {
            int count = settings.ElementCount;
            if (count < 3 || count > _elements.Length)
            {
                _pending = _ready = false;
                return false;
            }

            float uiScale = Main.UIScale;
            if (_ready && !_target.IsDisposed && !_target.IsContentLost && _count == count && _offset == settings.ElementIndexOffset
                && _anchor == settings.TopLeftAnchor && _uiScale == uiScale
                && _variation == variation && _textureGetter == settings.GetTextureMethod)
            {
                if (!hovered)
                {
                    Point mouse = Main.MouseScreen.ToPoint();
                    if (_hoverBounds.Contains(mouse))
                    {
                        for (int i = 0; i < _count && !hovered; i++)
                            hovered = _elements[i].Hover.Contains(mouse);
                    }
                }
                batch.Draw(_target, new Vector2(_bounds.X / uiScale, _bounds.Y / uiScale), null,
                    Color.White, 0f, Vector2.Zero, 1f / uiScale, SpriteEffects.None, 0f);
                return true;
            }

            _ready = false;
            _pending = Collect(settings, uiScale);
            _textureGetter = settings.GetTextureMethod;
            _anchor = settings.TopLeftAnchor;
            _uiScale = uiScale;
            _count = count;
            _offset = settings.ElementIndexOffset;
            _variation = variation;
            return false;
        }

        private bool Collect(in ResourceDrawSettings settings, float uiScale)
        {
            Vector2 anchor = settings.TopLeftAnchor;
            Rectangle bounds = Rectangle.Empty;
            int first = settings.ElementIndexOffset;
            int last = first + settings.ElementCount - 1;
            for (int i = 0; i < settings.ElementCount; i++)
            {
                settings.GetTextureMethod(first + i, first, last, out var asset, out Vector2 offset,
                    out float scale, out Rectangle? source);
                if (!asset.IsLoaded || scale != 1f)
                    return false;

                Texture2D texture = asset.Value;
                Rectangle rect = source ?? new Rectangle(0, 0, texture.Width, texture.Height);
                Vector2 size = new Vector2(rect.Width, rect.Height);
                Vector2 position = anchor + offset;
                Vector2 origin = settings.OffsetSpriteAnchor + size * settings.OffsetSpriteAnchorByTexturePercentile;
                Rectangle hover = rect;
                hover.X += (int)(position.X - origin.X);
                hover.Y += (int)(position.Y - origin.Y);
                _elements[i] = new Element { Texture = texture, Source = rect, Hover = hover, Position = position, Origin = origin };
                bounds = i == 0 ? hover : Rectangle.Union(bounds, hover);
                anchor += settings.OffsetPerDraw + size * settings.OffsetPerDrawByTexturePercentile;
            }

            _hoverBounds = bounds;
            int x = (int)Math.Floor(bounds.Left * uiScale) - 2;
            int y = (int)Math.Floor(bounds.Top * uiScale) - 2;
            _bounds = new Rectangle(x, y, (int)Math.Ceiling(bounds.Right * uiScale) + 2 - x,
                (int)Math.Ceiling(bounds.Bottom * uiScale) + 2 - y);
            return _bounds.Width <= 512 && _bounds.Height <= 512;
        }

        internal void Prepare(GraphicsDevice device, SpriteBatch batch)
        {
            if (!_pending)
                return;

            _pending = false;
            if (_target == null || _target.IsDisposed || _target.IsContentLost || _target.Width != _bounds.Width || _target.Height != _bounds.Height)
            {
                _target?.Dispose();
                _target = CreateTarget(device, _bounds.Width, _bounds.Height);
            }
            device.SetRenderTarget(_target);
            try
            {
                device.Clear(Color.Transparent);
                Matrix transform = Matrix.CreateScale(_uiScale, _uiScale, 1f);
                transform.M41 = -_bounds.X;
                transform.M42 = -_bounds.Y;
                batch.Begin(SpriteSortMode.Deferred, null, SamplerState.LinearClamp, null, null, null, transform);
                try
                {
                    for (int i = 0; i < _count; i++)
                    {
                        Element element = _elements[i];
                        batch.Draw(element.Texture, element.Position, element.Source, Color.White, 0f,
                            element.Origin, 1f, SpriteEffects.None, 0f);
                    }
                }
                finally
                {
                    batch.End();
                }
                _ready = true;
            }
            finally
            {
                device.SetRenderTarget(null);
            }
        }

        internal void Reset()
        {
            _target?.Dispose();
            _target = null;
            _pending = _ready = false;
            _textureGetter = null;
            Array.Clear(_elements, 0, _elements.Length);
        }
    }
}
