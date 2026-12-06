from pathlib import Path

ROOT = Path(".")
def replace_once(path, old, new):
    p = ROOT / path
    source = p.read_text()
    if new and new in source:
        return
    if old not in source:
        raise RuntimeError(f"Expected SwanStation code marker not found in {path}: {old[:100]!r}")
    p.write_text(source.replace(old, new, 1))

# The dual-source alpha blend decision must follow the filter selected for this batch,
# not the global 3D filter.
replace_once(
    "src/core/gpu_hw.h",
    """    if (m_texture_filtering == GPUTextureFilter::Bilinear || m_texture_filtering == GPUTextureFilter::JINC2 ||
        m_texture_filtering == GPUTextureFilter::xBR)""",
    """    const GPUTextureFilter filter = GetBatchTextureFilter();
    if (filter == GPUTextureFilter::Bilinear || filter == GPUTextureFilter::JINC2 ||
        filter == GPUTextureFilter::xBR)"""
)

# DuckStation selects sprite mode inside the flipped-quad UV fixup. In this
# SwanStation fork that helper was incorrectly declared static, which prevents
# it from accessing the active batch state. Make it an instance method, then
# apply the sprite-mode transition after the UV correction.
replace_once(
    "src/core/gpu_hw.h",
    """  static void HandleFlippedQuadTextureCoordinates(BatchVertex* vertices);""",
    """  void HandleFlippedQuadTextureCoordinates(BatchVertex* vertices);"""
)
replace_once(
    "src/core/gpu_hw.cpp",
    """    vertices[3].v++;
  }
}

void GPU_HW::ComputePolygonUVLimits""",
    """    vertices[3].v++;
  }

  if (m_allow_sprite_mode)
    SetBatchSpriteMode(zero_dudy && zero_dvdx);
}

void GPU_HW::ComputePolygonUVLimits"""
)

# OpenGL keeps blend state outside its shader/pipeline cache. The shader is
# selected by the active batch filter, so the blend state must also be refreshed
# when the batch switches between the independent 3D and 2D filters.
replace_once(
    "src/core/gpu_hw_opengl.h",
    """  GPUTransparencyMode m_current_transparency_mode = GPUTransparencyMode::Disabled;
  BatchRenderMode m_current_render_mode = BatchRenderMode::TransparencyDisabled;""",
    """  GPUTransparencyMode m_current_transparency_mode = GPUTransparencyMode::Disabled;
  BatchRenderMode m_current_render_mode = BatchRenderMode::TransparencyDisabled;
  GPUTextureFilter m_current_texture_filter = GPUTextureFilter::Nearest;
  bool m_blend_state_valid = false;"""
)
replace_once(
    "src/core/gpu_hw_opengl.cpp",
    """  if (m_current_transparency_mode != m_batch.transparency_mode || m_current_render_mode != render_mode)
  {
    m_current_transparency_mode = m_batch.transparency_mode;
    m_current_render_mode = render_mode;
    SetBlendMode();
  }""",
    """  const GPUTextureFilter batch_filter = GetBatchTextureFilter();
  if (!m_blend_state_valid || m_current_transparency_mode != m_batch.transparency_mode ||
      m_current_render_mode != render_mode || m_current_texture_filter != batch_filter)
  {
    m_current_transparency_mode = m_batch.transparency_mode;
    m_current_render_mode = render_mode;
    m_current_texture_filter = batch_filter;
    m_blend_state_valid = true;
    SetBlendMode();
  }"""
)

# Match DuckStation's sprite classifier: it must only classify the polygon.
# The previous adaptation also shifted UVs for reversed triangle mappings,
# which is not part of IsPossibleSpritePolygon upstream and can move sampled
# texels. Flipped-quad UV correction remains in its dedicated helper above.
replace_once(
    "src/core/gpu_hw.h",
    """  bool ClassifySpritePolygon(BatchVertex* vertices, uint32_t num_vertices) const;""",
    """  bool ClassifySpritePolygon(const BatchVertex* vertices) const;"""
)
replace_once(
    "src/core/gpu_hw.cpp",
    """bool GPU_HW::ClassifySpritePolygon(BatchVertex* vertices, uint32_t num_vertices) const
{
  const float abx = vertices[1].x - vertices[0].x;
  const float aby = vertices[1].y - vertices[0].y;
  const float bcx = vertices[2].x - vertices[1].x;
  const float bcy = vertices[2].y - vertices[1].y;
  const float cax = vertices[0].x - vertices[2].x;
  const float cay = vertices[0].y - vertices[2].y;

  const float dudx = -aby * static_cast<float>(vertices[2].u) - bcy * static_cast<float>(vertices[0].u) -
                     cay * static_cast<float>(vertices[1].u);
  const float dvdx = -aby * static_cast<float>(vertices[2].v) - bcy * static_cast<float>(vertices[0].v) -
                     cay * static_cast<float>(vertices[1].v);
  const float dudy = +abx * static_cast<float>(vertices[2].u) + bcx * static_cast<float>(vertices[0].u) +
                     cax * static_cast<float>(vertices[1].u);
  const float dvdy = +abx * static_cast<float>(vertices[2].v) + bcx * static_cast<float>(vertices[0].v) +
                     cax * static_cast<float>(vertices[1].v);
  const float area = bcx * cay - bcy * cax;
  const int32_t tex_area =
    (static_cast<int32_t>(vertices[1].u) - static_cast<int32_t>(vertices[0].u)) *
      (static_cast<int32_t>(vertices[2].v) - static_cast<int32_t>(vertices[0].v)) -
    (static_cast<int32_t>(vertices[2].u) - static_cast<int32_t>(vertices[0].u)) *
      (static_cast<int32_t>(vertices[1].v) - static_cast<int32_t>(vertices[0].v));

  // Degenerate primitives inherit the current batch classification.
  if (area == 0.0f || tex_area == 0)
    return m_batch.sprite_mode;

  const float rcp_area = 1.0f / area;
  const float dudx_area = dudx * rcp_area;
  const float dudy_area = dudy * rcp_area;
  const float dvdx_area = dvdx * rcp_area;
  const float dvdy_area = dvdy * rcp_area;
  const bool neg_dudx = dudx_area < 0.0f;
  const bool neg_dudy = dudy_area < 0.0f;
  const bool neg_dvdx = dvdx_area < 0.0f;
  const bool neg_dvdy = dvdy_area < 0.0f;
  const bool zero_dudx = dudx_area == 0.0f;
  const bool zero_dudy = dudy_area == 0.0f;
  const bool zero_dvdx = dvdx_area == 0.0f;
  const bool zero_dvdy = dvdy_area == 0.0f;

  // Preserve nearest-neighbour texel coverage for sprites whose UVs run backwards.
  if ((neg_dudx && zero_dudy) || (neg_dudy && zero_dudx))
  {
    for (uint32_t i = 0; i < num_vertices; i++)
      vertices[i].u++;
  }
  if ((neg_dvdx && zero_dvdy) || (neg_dvdy && zero_dvdx))
  {
    for (uint32_t i = 0; i < num_vertices; i++)
      vertices[i].v++;
  }

  // Axis-aligned UV derivatives identify flat 2D sprite polygons.
  return zero_dudy && zero_dvdx;
}""",
    """bool GPU_HW::ClassifySpritePolygon(const BatchVertex* vertices) const
{
  const float abx = vertices[1].x - vertices[0].x;
  const float aby = vertices[1].y - vertices[0].y;
  const float bcx = vertices[2].x - vertices[1].x;
  const float bcy = vertices[2].y - vertices[1].y;
  const float cax = vertices[0].x - vertices[2].x;
  const float cay = vertices[0].y - vertices[2].y;
  const float dvdx = -aby * static_cast<float>(vertices[2].v) - bcy * static_cast<float>(vertices[0].v) -
                     cay * static_cast<float>(vertices[1].v);
  const float dudy = +abx * static_cast<float>(vertices[2].u) + bcx * static_cast<float>(vertices[0].u) +
                     cax * static_cast<float>(vertices[1].u);
  const float area = bcx * cay - bcy * cax;
  const int32_t tex_area =
    (static_cast<int32_t>(vertices[1].u) - static_cast<int32_t>(vertices[0].u)) *
      (static_cast<int32_t>(vertices[2].v) - static_cast<int32_t>(vertices[0].v)) -
    (static_cast<int32_t>(vertices[2].u) - static_cast<int32_t>(vertices[0].u)) *
      (static_cast<int32_t>(vertices[1].v) - static_cast<int32_t>(vertices[0].v));

  if (area == 0.0f || tex_area == 0)
    return m_batch.sprite_mode;

  const float rcp_area = 1.0f / area;
  const bool zero_dudy = ((dudy * rcp_area) == 0.0f);
  const bool zero_dvdx = ((dvdx * rcp_area) == 0.0f);
  return (zero_dudy && zero_dvdx);
}"""
)
replace_once(
    "src/core/gpu_hw.cpp",
    """      else if (textured && m_allow_sprite_mode)
        SetBatchSpriteMode((pgxp && !is_3d) || ClassifySpritePolygon(vertices.data(), num_vertices));
      else if (!textured)
        SetBatchSpriteMode(false);""",
    """      else if (m_allow_sprite_mode)
        SetBatchSpriteMode((pgxp && !is_3d) || ClassifySpritePolygon(vertices.data()));"""
)

# Match DuckStation's primitive transitions too: rectangles switch to sprite
# mode whenever the two filters differ, and line primitives do not forcibly
# overwrite the prior batch classification.
replace_once(
    "src/core/gpu_hw.cpp",
    """      SetBatchSpriteMode(m_allow_sprite_mode && rc.texture_enable);""",
    """      SetBatchSpriteMode(m_allow_sprite_mode);"""
)
replace_once(
    "src/core/gpu_hw.cpp",
    """    case GPUPrimitive::Line:
    {
      SetBatchSpriteMode(false);
      if (m_batch.use_depth_buffer)""",
    """    case GPUPrimitive::Line:
    {
      if (m_batch.use_depth_buffer)"""
)

# Untextured polygons and lines must leave sprite mode before their batch is submitted.
replace_once(
    "src/core/gpu_hw.cpp",
    """      if (rc.quad_polygon && m_resolution_scale > 1)
        HandleFlippedQuadTextureCoordinates(vertices.data());""",
    ""
)

polygon_marker = """      if (textured && m_allow_sprite_mode)
        SetBatchSpriteMode(ClassifySpritePolygon(vertices.data(), num_vertices));"""
polygon_new = """      const bool is_3d = (vertices[0].w != vertices[1].w || vertices[0].w != vertices[2].w);
      if (m_resolution_scale > 1 && !is_3d && rc.quad_polygon)
        HandleFlippedQuadTextureCoordinates(vertices.data());
      else if (textured && m_allow_sprite_mode)
        SetBatchSpriteMode((pgxp && !is_3d) || ClassifySpritePolygon(vertices.data(), num_vertices));
      else if (!textured)
        SetBatchSpriteMode(false);"""
replace_once("src/core/gpu_hw.cpp", polygon_marker, polygon_new)

line_marker = """    case GPUPrimitive::Line:
    {
      if (m_batch.use_depth_buffer)"""
line_new = """    case GPUPrimitive::Line:
    {
      SetBatchSpriteMode(false);
      if (m_batch.use_depth_buffer)"""
replace_once("src/core/gpu_hw.cpp", line_marker, line_new)


# Both filtering modes must be checked against the backend's dual-source blend
# capability. SwanStation's old global-only fallback can leave the sprite
# filter selecting a shader path that the active renderer cannot blend.
def replace_all(path, old, new):
    p = ROOT / path
    source = p.read_text()
    count = source.count(old)
    if count == 0:
        # Patch 0002 may already have updated both fallback sites while adding
        # the independent sprite filter. In that case this finishing pass is
        # intentionally idempotent; verify both sites are covered before
        # accepting the missing legacy marker.
        sprite_fallbacks = source.count("TextureFilterRequiresDualSourceBlend(m_sprite_texture_filtering)")
        if new in source or sprite_fallbacks >= 2:
            return
        raise RuntimeError(
            f"Expected dual-source fallback marker not found in {path}; "
            f"verified sprite fallback sites: {sprite_fallbacks}/2"
        )
    p.write_text(source.replace(old, new))

replace_all(
    "src/core/gpu_hw.cpp",
    """  if (!m_supports_dual_source_blend && TextureFilterRequiresDualSourceBlend(m_texture_filtering))
  {
    m_texture_filtering = GPUTextureFilter::Nearest;
  }""",
    """  if (!m_supports_dual_source_blend)
  {
    if (TextureFilterRequiresDualSourceBlend(m_texture_filtering))
      m_texture_filtering = GPUTextureFilter::Nearest;
    if (TextureFilterRequiresDualSourceBlend(m_sprite_texture_filtering))
      m_sprite_texture_filtering = GPUTextureFilter::Nearest;
  }"""
)

replace_all(
    "src/core/gpu_hw.cpp",
    """  if (!m_supports_dual_source_blend && TextureFilterRequiresDualSourceBlend(m_texture_filtering))
    m_texture_filtering = GPUTextureFilter::Nearest;""",
    """  if (!m_supports_dual_source_blend)
  {
    if (TextureFilterRequiresDualSourceBlend(m_texture_filtering))
      m_texture_filtering = GPUTextureFilter::Nearest;
    if (TextureFilterRequiresDualSourceBlend(m_sprite_texture_filtering))
      m_sprite_texture_filtering = GPUTextureFilter::Nearest;
  }"""
)



print("Sprite-filter alpha, backend fallback, PGXP-aware sprite classification, and batch transitions applied.")
