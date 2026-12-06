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

print("Sprite-filter batch alpha and non-textured transitions applied.")
