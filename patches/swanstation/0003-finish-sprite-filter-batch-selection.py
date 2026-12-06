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
