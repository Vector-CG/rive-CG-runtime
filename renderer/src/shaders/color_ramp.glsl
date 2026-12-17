/*
 * Copyright 2022 Rive
 */

// This shader draws horizontal color ramps into a gradient texture, which will
// later be sampled by the renderer for drawing gradients.

#ifdef @VERTEX
ATTR_BLOCK_BEGIN(Attrs)
  #ifdef SPLIT_UINT4_ATTRIBUTES
ATTR(0, uint, @a_spanX);
ATTR(1, uint, @a_yWithFlags);
ATTR(2, uint, @a_spanPadding0);
ATTR(3, uint, @a_spanPadding1);
ATTR(4, uint, @a_color0RG);
ATTR(5, uint, @a_color0BA);
ATTR(6, uint, @a_color1RG);
ATTR(7, uint, @a_color1BA);
  #else
ATTR(0, uint4, @a_span); // [spanX, y, unused, unused]
// CG: [color0, color1], each as 4 half floats.
ATTR(1, uint4, @a_spanColors);
  #endif
ATTR_BLOCK_END
#endif

VARYING_BLOCK_BEGIN
NO_PERSPECTIVE VARYING(0, half4, v_rampColor);
VARYING_BLOCK_END

#ifdef @VERTEX
VERTEX_TEXTURE_BLOCK_BEGIN
VERTEX_TEXTURE_BLOCK_END

VERTEX_STORAGE_BUFFER_BLOCK_BEGIN
VERTEX_STORAGE_BUFFER_BLOCK_END

VERTEX_MAIN(@colorRampVertexMain, Attrs, attrs, _vertexID, _instanceID)
{
  #ifdef SPLIT_UINT4_ATTRIBUTES
  ATTR_UNPACK(_instanceID, attrs, @a_spanX, uint);
  ATTR_UNPACK(_instanceID, attrs, @a_yWithFlags, uint);
  ATTR_UNPACK(_instanceID, attrs, @a_color0RG, uint);
  ATTR_UNPACK(_instanceID, attrs, @a_color0BA, uint);
  ATTR_UNPACK(_instanceID, attrs, @a_color1RG, uint);
  ATTR_UNPACK(_instanceID, attrs, @a_color1BA, uint);
  uint4 @a_span = uint4(@a_spanX, @a_yWithFlags, 0u, 0u);
  uint4 @a_spanColors =
      uint4(@a_color0RG, @a_color0BA, @a_color1RG, @a_color1BA);
  #else
  ATTR_UNPACK(_instanceID, attrs, @a_span, uint4);
  ATTR_UNPACK(_instanceID, attrs, @a_spanColors, uint4);
  #endif
  VARYING_INIT(v_rampColor, half4);

  int columnWithinSpan = _vertexID >> 1;
  float x = float(
                columnWithinSpan <= 1 ? @a_span.x & 0xffffu : @a_span.x >> 16) /
            65536.;
  float offsetY = (_vertexID & 1) == 0 ? .0 : 1.;
  if (uniforms.gradInverseViewportY < .0)
  {
    // Swap the top and bottom vertices to make sure we always emit
    // clockwise triangles. vertices.
    offsetY = 1. - offsetY;
  }
  uint yWithFlags = @a_span.y;
  float y = float(yWithFlags & ~GRAD_SPAN_FLAGS_MASK) + offsetY;
  if ((yWithFlags & GRAD_SPAN_FLAG_LEFT_BORDER) != 0u && columnWithinSpan == 0)
  {
    if ((yWithFlags & GRAD_SPAN_FLAG_COMPLEX_BORDER) != 0u)
      x = .0; // Borders of complex gradients go to the far edge.
    else
      // Simple gradients are empty with 1px borders on either side.
      x -= GRAD_TEXTURE_INVERSE_WIDTH;
  }
  if ((yWithFlags & GRAD_SPAN_FLAG_RIGHT_BORDER) != 0u && columnWithinSpan == 3)
  {
    if ((yWithFlags & GRAD_SPAN_FLAG_COMPLEX_BORDER) != 0u)
      x = 1.; // Borders of complex gradients go to the far edge.
    else
      // Simple gradients are empty with 1px borders on either side.
      x += GRAD_TEXTURE_INVERSE_WIDTH;
  }
  uint2 packedColor = columnWithinSpan <= 1 ? @a_spanColors.xy
                                            : @a_spanColors.zw;
  v_rampColor.rg = unpackHalf2x16(packedColor.x);
  v_rampColor.ba = unpackHalf2x16(packedColor.y);

  float4 pos = pixel_coord_to_clip_coord(
      float2(x, y),
      2.,
      uniforms.gradInverseViewportY);
  #ifdef @POST_INVERT_Y
  pos.y = -pos.y;
  #endif

  VARYING_PACK(v_rampColor);
  EMIT_VERTEX(pos);
}
#endif

#ifdef @FRAGMENT
FRAG_TEXTURE_BLOCK_BEGIN
FRAG_TEXTURE_BLOCK_END

FRAG_DATA_MAIN(half4, @colorRampFragmentMain)
{
  VARYING_UNPACK(v_rampColor, half4);
  EMIT_FRAG_DATA(v_rampColor);
}
#endif
