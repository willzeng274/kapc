#version 440

layout(location = 0) in vec2 at;
layout(location = 0) out vec4 colour;
layout(std140, binding = 0) uniform Values {
  mat4 matrix;
  float opacity;
  float planes; // 2 if both colour values are in one, and otherwise 3
};
layout(binding = 1) uniform sampler2D brightness;
layout(binding = 2) uniform sampler2D blue;
layout(binding = 3) uniform sampler2D red;

// BT.709, where black is 16 and white 235 (ITU-R BT.709-6, 3 and 4).
void main() {
  float y = (texture(brightness, at).r * 255.0 - 16.0) / 219.0;
  vec2 both = planes < 2.5 ? texture(blue, at).rg : vec2(texture(blue, at).r, texture(red, at).r);
  vec2 c = (both * 255.0 - 128.0) / 224.0;
  vec3 rgb = vec3(y + 1.5748 * c.y, y - 0.1873 * c.x - 0.4681 * c.y, y + 1.8556 * c.x);
  colour = vec4(clamp(rgb, 0.0, 1.0), 1.0) * opacity;
}
