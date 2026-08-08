

bool Cull(vec3 minP, vec3 maxP, mat4 projMat)
{
  mat4 base = mat4(0);
  vec3 diff = maxP - minP;
  base[0][0] = diff[0];
  base[1][1] = diff[1];
  base[2][2] = diff[2];
  base[3] = vec4(minP, 1.0);
  base = projMat * base;
  vec3 minV;
  vec3 maxV;
  {
    const mat4 mask = mat4(
          0, 0, 0, 1,
          1, 0, 0, 1,
          0, 1, 0, 1,
          0, 0, 1, 1);
    mat4 points = base * mask;
    points[0] /= abs(points[0][3]);
    points[1] /= abs(points[1][3]);
    points[2] /= abs(points[2][3]);
    points[3] /= abs(points[3][3]);
    minV = min(min(points[0].xyz, points[1].xyz), min(points[2].xyz, points[3].xyz));
    maxV = max(max(points[0].xyz, points[1].xyz), max(points[2].xyz, points[3].xyz));
  }
  {
    const mat4 mask = mat4(
          1, 1, 0, 1,
          1, 0, 1, 1,
          0, 1, 1, 1,
          1, 1, 1, 1);
    mat4 points = base * mask;
    points[0] /= abs(points[0][3]);
    points[1] /= abs(points[1][3]);
    points[2] /= abs(points[2][3]);
    points[3] /= abs(points[3][3]);
    minV = min(minV,min(min(points[0].xyz, points[1].xyz), min(points[2].xyz, points[3].xyz)));
    maxV = max(maxV,max(max(points[0].xyz, points[1].xyz), max(points[2].xyz, points[3].xyz)));
  }
  return any(lessThan(maxV, vec3(-1, -1, 0))) || any(greaterThan(minV, vec3(1, 1, 1)));
}

// Converts a color from sRGB gamma to linear light gamma
vec3 toLinear(vec3 sRGB)
{
  bvec3 cutoff = lessThan(sRGB, vec3(0.04045));
  vec3 higher = pow((sRGB + vec3(0.055)) / vec3(1.055), vec3(2.4));
  vec3 lower = sRGB / vec3(12.92);

  return mix(higher, lower, cutoff);
}

// Converts a color from linear light gamma to sRGB gamma
vec3 fromLinear(vec3 linearRGB)
{
  bvec3 cutoff = lessThan(linearRGB, vec3(0.0031308));
  vec3 higher = vec3(1.055) * pow(linearRGB, vec3(1.0 / 2.4)) - vec3(0.055);
  vec3 lower = linearRGB * vec3(12.92);

  return mix(higher, lower, cutoff);
}


vec4 toLinear(vec4 sRGB)
{
  sRGB.rgb = toLinear(sRGB.rgb);
  return sRGB;
}

// Converts a color from linear light gamma to sRGB gamma
vec4 fromLinear(vec4 linearRGB)
{
  linearRGB.rgb = fromLinear(linearRGB.rgb);
  return linearRGB;
}
