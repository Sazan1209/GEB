

bool Cull(vec3 minP, vec3 maxP, mat4 projMat)
{
  mat4 base = mat4(0);
  vec3 diff = maxP - minP;
  base[0][0] = diff[0];
  base[1][1] = diff[1];
  base[2][2] = diff[2];
  base[3] = vec4(minP, 1.0);
  base = transpose(projMat * base);
  bool res = false;
  {
    const mat4 mask1 = transpose(mat4(
          0, 0, 0, 1,
          1, 0, 0, 1,
          0, 1, 0, 1,
          0, 0, 1, 1));
    const mat4 mask2 = transpose(mat4(
          1, 1, 0, 1,
          1, 0, 1, 1,
          0, 1, 1, 1,
          1, 1, 1, 1));
    mat4 points1 = mask1 * base;
    mat4 points2 = mask2 * base;
    points1[2] /= abs(points1[3]);
    points2[2] /= abs(points2[3]);
    res = res || all(lessThan(max(points1[2], points2[2]), vec4(-1.0)));
    res = res || all(greaterThan(min(points1[2], points2[2]), vec4(1.0)));
    const mat4 diff = mat4(
          1, 0, 0, -1,
          1, 0, 0, 1,
          0, 1, 0, -1,
          0, 1, 0, 1);
    points1 = points1 * diff;
    points2 = points2 * diff;

    res = res || all(greaterThan(min(points1[0], points2[0]), vec4(0.0)));
    res = res || all(lessThan(max(points1[1], points2[1]), vec4(0.0)));
    res = res || all(greaterThan(min(points1[2], points2[2]), vec4(0.0)));
    res = res || all(lessThan(max(points1[3], points2[3]), vec4(0.0)));
  }
  return res;
}

// Orthogonal culling with no near plane
bool CullShadow(vec3 minP, vec3 maxP, mat4 projMat)
{
  mat4 base = mat4(0);
  vec3 diff = maxP - minP;
  base[0][0] = diff[0];
  base[1][1] = diff[1];
  base[2][2] = diff[2];
  base[3] = vec4(minP, 1.0);
  base = projMat * base;
  bool res = false;
  {
    const mat4 mask1 = mat4(
          0, 0, 0, 1,
          1, 0, 0, 1,
          0, 1, 0, 1,
          0, 0, 1, 1);
    const mat4 mask2 = mat4(
          1, 1, 0, 1,
          1, 0, 1, 1,
          0, 1, 1, 1,
          1, 1, 1, 1);
    mat4 points1 = base * mask1;
    mat4 points2 = base * mask2;
    vec3 tmp1 = max(max(points1[0].xyz, points1[1].xyz), max(points1[2].xyz, points1[3].xyz));
    vec3 tmp2 = max(max(points2[0].xyz, points2[1].xyz), max(points2[2].xyz, points2[3].xyz));
    vec3 maxP = max(tmp1, tmp2);
    res = res || any(lessThan(maxP.xy, vec2(-1.0)));
    tmp1 = min(min(points1[0].xyz, points1[1].xyz), min(points1[2].xyz, points1[3].xyz));
    tmp2 = min(min(points2[0].xyz, points2[1].xyz), min(points2[2].xyz, points2[3].xyz));
    vec3 minP = min(tmp1, tmp2);
    res = res || any(greaterThan(minP, vec3(1.0)));
  }
  return res;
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
