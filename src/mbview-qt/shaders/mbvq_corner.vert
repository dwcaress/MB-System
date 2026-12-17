/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_corner.vert  12/15/2026
 *
 *    Copyright (c) 2026 by
 *    Christian dos Santos Ferreira, MARUM, University of Bremen
 *    David W. Caress, Monterey Bay Aquarium Research Institute
 *    Dale N. Chayes, Center for Coastal and Ocean Mapping
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/* mbview-qt (QRhi): a picture over a corner of the view (the axes,
   mbvq_axes.h), a quad of four corners drawn as a triangle strip: each
   corner's position in normalized device coordinates and its texture
   coordinates, the texture's first row at the top */
#version 440

layout(location = 0) in vec2 position;
layout(location = 1) in vec2 texcoord;

layout(location = 0) out vec2 v_texcoord;

void main() {
  v_texcoord = texcoord;
  gl_Position = vec4(position, 0.0, 1.0);
}
