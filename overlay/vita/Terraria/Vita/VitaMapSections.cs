using System;
using System.Diagnostics;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;
using Terraria.Map;
using Terraria.Testing;

namespace Terraria;

public partial class MapRenderer
{
    private const int VitaMapRowsPerStep = 6;
    // Start one more small batch only while under 1.4 ms of color work.
    private static readonly long VitaMapColorBudgetTicks = Math.Max(1, Stopwatch.Frequency * 14 / 10000);
    private static readonly Color[] _vitaMapSectionColors = new Color[Main.sectionWidth * Main.sectionHeight];
    private static Color[] _vitaDebugMapSectionColors;
    private static Texture2D _vitaMapSectionTexture;
    private static WorldSections _vitaMapSectionOwner;
    private static Point _vitaMapSection;
    private static int _vitaMapRowsPrepared = -1;
    private static bool _vitaMapHasPixels;

    internal static void UpdateVitaMapSections(WorldSections sections, Vector2 playerPosition,
        TimeLogger.StartTimestamp frameStart)
    {
        if (_vitaMapSectionOwner != sections)
        {
            _vitaMapSectionOwner = sections;
            _vitaMapRowsPrepared = -1;
        }

        if (_vitaMapRowsPrepared == Main.sectionHeight)
        {
            // Publish a complete section on a frame without color preparation.
            if (PublishVitaMapSection(_vitaMapSection, _vitaMapSectionColors))
                CompleteVitaMapSection(sections);
            return;
        }

        while (frameStart.ElapsedTicks < VitaMapColorBudgetTicks)
        {
            if (_vitaMapRowsPrepared < 0)
            {
                if (!sections.GetNextMapDraw(playerPosition, out int x, out int y))
                {
                    DebugOptions.unlockMap = 0;
                    return;
                }

                _vitaMapSection = new Point(x, y);
                RestartVitaMapSection();
                if (DebugOptions.unlockMap != 0 && sections.SectionLoaded(x, y))
                {
                    Main.Map.UnlockMapSection(x, y);
                    return;
                }
            }

            PrepareVitaMapRows(Main.Map);
            if (_vitaMapRowsPrepared == Main.sectionHeight)
            {
                if (_vitaMapHasPixels)
                    return;

                // An all-zero source with AlphaBlend has no effect on the map target.
                CompleteVitaMapSection(sections);
            }
        }
    }

    internal static void CancelVitaMapSection(WorldSections sections)
    {
        if (_vitaMapSectionOwner == sections)
            _vitaMapRowsPrepared = -1;
    }

    private static void RestartVitaMapSection()
    {
        _vitaMapRowsPrepared = 0;
        _vitaMapHasPixels = false;
    }

    private static void PrepareVitaMapRows(WorldMap map)
    {
        int firstRow = _vitaMapRowsPrepared;
        int endRow = Math.Min(firstRow + VitaMapRowsPerStep, Main.sectionHeight);
        _vitaMapHasPixels |= FillVitaMapRows(map, _vitaMapSection, _vitaMapSectionColors, firstRow, endRow);
        _vitaMapRowsPrepared = endRow;
    }

    // The world-generation debug preview still draws its requested sections immediately.
    public static void DrawToMap_Section(int secX, int secY)
    {
        _vitaDebugMapSectionColors ??= new Color[Main.sectionWidth * Main.sectionHeight];
        Point section = new Point(secX, secY);
        if (FillVitaMapRows(Main.Map, section, _vitaDebugMapSectionColors, 0, Main.sectionHeight))
            PublishVitaMapSection(section, _vitaDebugMapSectionColors);
    }

    private static bool FillVitaMapRows(WorldMap map, Point section, Color[] colors, int firstRow, int endRow)
    {
        int left = section.X * Main.sectionWidth;
        int top = section.Y * Main.sectionHeight;
        Array.Clear(colors, firstRow * Main.sectionWidth, (endRow - firstRow) * Main.sectionWidth);

        // The palette uses type, light and paint. The empty tile maps to transparent black.
        MapTile previous = default;
        Color color = Color.Transparent;
        bool hasPixels = false;
        for (int x = 0; x < Main.sectionWidth; x++)
        {
            MapTile[] column = map.GetVitaMapColumn(left + x, top + firstRow);
            if (column == null)
                continue;

            for (int row = firstRow; row < endRow; row++)
            {
                MapTile tile = column[top + row];
                if (!tile.Equals(previous))
                {
                    color = MapHelper.GetMapTileXnaColor(tile, left + x, top + row);
                    previous = tile;
                }
                colors[row * Main.sectionWidth + x] = color;
                hasPixels |= color.PackedValue != 0;
            }
        }
        return hasPixels;
    }

    private static void UpdatePreparedVitaMapPixels(int x, int y, int width, int height, Color color)
    {
        if (_vitaMapRowsPrepared <= 0)
            return;

        int left = _vitaMapSection.X * Main.sectionWidth;
        int top = _vitaMapSection.Y * Main.sectionHeight;
        int startX = Math.Max(x - left, 0);
        int endX = Math.Min(x + width - left, Main.sectionWidth);
        int startY = Math.Max(y - top, 0);
        int endY = Math.Min(y + height - top, _vitaMapRowsPrepared);
        if (startX >= endX || startY >= endY)
            return;

        // Ordinary map updates can consume dirtiness before this section is published.
        for (int row = startY; row < endY; row++)
            for (int column = startX; column < endX; column++)
                _vitaMapSectionColors[row * Main.sectionWidth + column] = color;
        _vitaMapHasPixels |= color.PackedValue != 0;
    }

    private static bool PublishVitaMapSection(Point section, Color[] colors)
    {
        int x = section.X * Main.sectionWidth;
        int y = section.Y * Main.sectionHeight;
        int targetX = x / textureMaxWidth;
        int targetY = y / textureMaxHeight;
        if (!checkMap(targetX, targetY))
            return false;

        if (_vitaMapSectionTexture == null || _vitaMapSectionTexture.IsDisposed)
            _vitaMapSectionTexture = new Texture2D(GraphicsDevice, Main.sectionWidth, Main.sectionHeight);
        _vitaMapSectionTexture.SetData(colors);

        try
        {
            GraphicsDevice.SetRenderTarget(mapTarget[targetX, targetY]);
        }
        catch (ObjectDisposedException)
        {
            initMap[targetX, targetY] = false;
            return false;
        }

        Main.spriteBatch.Begin(SpriteSortMode.Immediate, BlendState.AlphaBlend);
        Main.spriteBatch.Draw(_vitaMapSectionTexture, new Vector2(x % textureMaxWidth, y % textureMaxHeight), Color.White);
        Main.spriteBatch.End();
        GraphicsDevice.SetRenderTarget(null);
        return true;
    }

    private static void CompleteVitaMapSection(WorldSections sections)
    {
        sections.MarkVitaMapSectionDrawn(_vitaMapSection.X, _vitaMapSection.Y);
        _vitaMapRowsPrepared = -1;
    }
}
