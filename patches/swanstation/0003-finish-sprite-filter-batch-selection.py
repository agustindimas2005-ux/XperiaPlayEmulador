from pathlib import Path

ROOT = Path(".")
def replace_once(path, old, new):
    p = ROOT / path
    source = p.read_text()
    if new in source:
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

# Untextured polygons and lines must leave sprite mode before their batch is submitted.
polygon_marker = """      if (textured && m_allow_sprite_mode)
        SetBatchSpriteMode(ClassifySpritePolygon(vertices.data(), num_vertices));"""
polygon_new = polygon_marker + """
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
    if new in source:
        return
    count = source.count(old)
    if count == 0:
        # Accept an already-correct implementation, but fail loudly if neither
        # form exists so a future upstream source change cannot silently skip it.
        if "TextureFilterRequiresDualSourceBlend(m_sprite_texture_filtering)" in source:
            return
        raise RuntimeError(f"Expected dual-source fallback marker not found in {path}")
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


# Match DuckStation's PGXP-aware polygon classification. In particular, do not
# apply the flipped-quad sprite correction to primitives that PGXP identifies
# as genuine 3D geometry.
replace_once(
    "src/core/gpu_hw.cpp",
    """      if (rc.quad_polygon && m_resolution_scale > 1)
        HandleFlippedQuadTextureCoordinates(vertices.data());""",
    ""
)

replace_once(
    "src/core/gpu_hw.cpp",
    """      if (textured && m_allow_sprite_mode)
        SetBatchSpriteMode(ClassifySpritePolygon(vertices.data(), num_vertices));""",
    """      const bool is_3d = (vertices[0].w != vertices[1].w || vertices[0].w != vertices[2].w);
      if (m_resolution_scale > 1 && !is_3d && rc.quad_polygon)
        HandleFlippedQuadTextureCoordinates(vertices.data());
      else if (textured && m_allow_sprite_mode)
        SetBatchSpriteMode((pgxp && !is_3d) || ClassifySpritePolygon(vertices.data(), num_vertices));"""
)

print("Sprite-filter alpha, backend fallback, PGXP-aware sprite classification, and batch transitions applied.")
