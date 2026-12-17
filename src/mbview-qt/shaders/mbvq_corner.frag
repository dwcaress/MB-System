/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_corner.frag  12/15/2026
 *
 *    Copyright (c) 2026 by
 *    Christian dos Santos Ferreira, MARUM, University of Bremen
 *    David W. Caress, Monterey Bay Aquarium Research Institute
 *    Dale N. Chayes, Center for Coastal and Ocean Mapping
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/* mbview-qt (QRhi): the texel of the corner picture under the pixel, its
   colour premultiplied by its alpha (the pipeline blends it so), one texel
   per pixel */
#version 440

layout(location = 0) in vec2 v_texcoord;

layout(location = 0) out vec4 frag_colour;

layout(binding = 1) uniform sampler2D picture;

void main() {
  frag_colour = texture(picture, v_texcoord);
}
