using System.Collections.Generic;
using UnityEngine;

// Swap only the sampled texture, leaving all ROM-coordinate layout calculations intact.
public static class SmoothArtwork
{
    private static readonly Dictionary<Texture, Texture> Cache = new Dictionary<Texture, Texture>();

    public static Texture Resolve(Texture source)
    {
        if (source == null) return null;
        Texture result;
        if (Cache.TryGetValue(source, out result)) return result;
        result = Resources.Load<Texture2D>("SmoothedArtwork/" + source.name);
        if (result == null) result = source;
        result.filterMode = FilterMode.Bilinear;
        Cache.Add(source, result);
        return result;
    }

    public static void DrawTexture(Rect position, Texture texture)
    {
        GUI.DrawTexture(position, Resolve(texture));
    }

    public static void DrawTexture(Rect position, Texture texture, ScaleMode scaleMode, bool alphaBlend = true)
    {
        GUI.DrawTexture(position, Resolve(texture), scaleMode, alphaBlend);
    }

    public static void DrawTextureWithTexCoords(Rect position, Texture texture, Rect texCoords, bool alphaBlend = true)
    {
        GUI.DrawTextureWithTexCoords(position, Resolve(texture), texCoords, alphaBlend);
    }
}
