#version 440

layout(location = 0) in vec4 position;
layout(location = 1) in vec2 place;
layout(location = 0) out vec2 at;
layout(std140, binding = 0) uniform Values {
  mat4 matrix;
  float opacity;
  float planes;
};

void main() {
  at = place;
  gl_Position = matrix * position;
}
