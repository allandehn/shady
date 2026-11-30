# Third-party notices for the bundled GLSL Studies examples

This is the subset of notices from [gokayfem/glsl-studies](https://github.com/gokayfem/glsl-studies)
(commit bda440a) that apply to the sixteen studies Shady ships. Per-shader credits,
including research references, are listed in the upstream
[credit.md](https://github.com/gokayfem/glsl-studies/blob/bda440a49f1601735a5247e66304b60281463c2d/credit.md).
The studies themselves are MIT, copyright (c) 2026 Gökay Aydoğan; see [LICENSE](LICENSE).

## David Hoskins — Hash without Sine

Variants of this hash appear in the sculpt and material common layers, all fur, fibre, leaf and terrain studies, and 70 of the study-union shaders. Those 70 are mechanical 11, construction 01–09, textiles 05–14, wear 10–16, liquids 01–15, ice 01–11, plants 01–15 and animal 01–02. The [per-file credits](credit.md) identify each use. [Original shader](https://www.shadertoy.com/view/4djSRW) · [Published copy with notice](https://github.com/dartmouth-vcl/sparse-conv-gpis-shadertoy/blob/master/hash.glsl)

```text
Copyright (c)2014 David Hoskins.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Inigo Quilez — box and capped-cylinder distance functions

The material and sculpt common layers use Quilez’s box and capped-cylinder functions. Sculpt tools 21, 22 and 25 also use this distance construction. Microsoft’s sample preserves Quilez’s MIT notice alongside the primitives. Other studies using the same construction are listed in the [distance formula credits](credit.md#distance-formulas).

### Quadratic distance blends

The material and sculpt common layers mix signed distances using Quilez’s quadratic smooth minimum and maximum. The per-shader entries identify local versions of these blends. Microsoft’s sample publishes the polynomial forms with Quilez’s MIT notice. [DirectX source and notice](https://github.com/microsoft/DirectX-Graphics-Samples/blob/35f6060f2e1884c9807a965a265fa5c6b0326995/Samples/Desktop/D3D12Raytracing/src/D3D12RaytracingProceduralGeometry/SignedDistancePrimitives.hlsli) · [Per-shader credits](credit.md#code-adapted-from-published-snippets)

### Voronoi edges

The common layers’ `voronoi2` and `voronoi3` and the citrus study’s `citrusVoronoi` use Quilez’s nearest-cell and bisector search. Cycles identifies the original Voronoi shaders and records Quilez’s 2013 MIT grant for them. [Original Voronoi edges shader](https://www.shadertoy.com/view/ldl3W8) · [Cycles attribution and SPDX notice](https://github.com/blender/blender/blob/c7fc78b81ecb8beb332d064f572d8e2ed9219717/intern/cycles/kernel/svm/voronoi.h#L8-L23)

### Round cone and ellipsoid

The wax study uses Quilez’s round cone between two sphere centers. The kelp study and fur studies 01–03 and 05–10 use his ellipsoid distance bound. A published copy of his primitives demo includes both functions and the original MIT notice. [Original primitives shader](https://www.shadertoy.com/view/Xds3zN) · [Copy with the original notice](https://codepen.io/kynd/pen/dyxzyjV)

The following MIT notice covers the Quilez helpers identified above.

```text
MIT License
Copyright(c) 2013 Inigo Quilez

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files(the Software), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is furnished
to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS
OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR
IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## Austin Appleby — MurmurHash3 finalizer

The following studies adapt the integer-mixing rounds from Austin Appleby’s `fmix32` for their procedural variation. Appleby placed MurmurHash3 in the public domain. [Upstream source and dedication](https://github.com/aappleby/smhasher/blob/master/src/MurmurHash3.cpp)

[Fish scales](credit.md#shader-animal-lib-13-fish-scales) · [Agate slice with bands growing inward from a cavity](credit.md#shader-minerals-lib-01-agate-slice-with-bands-growing-inward-from-a-cavity) · [Quartz points lining a geode](credit.md#shader-minerals-lib-02-quartz-points-lining-a-geode) · [Splitting mica sheets](credit.md#shader-minerals-lib-03-splitting-mica-sheets) · [Intergrown pyrite cubes](credit.md#shader-minerals-lib-04-intergrown-pyrite-cubes) · [Porous travertine](credit.md#shader-minerals-lib-05-porous-travertine) · [Interlocking granite grains](credit.md#shader-minerals-lib-06-interlocking-granite-grains) · [Garnet crystals embedded in schist](credit.md#shader-minerals-lib-07-garnet-crystals-embedded-in-schist) · [Fossil fragments in a limestone cut](credit.md#shader-minerals-lib-08-fossil-fragments-in-a-limestone-cut) · [Crossed metal bands in an etched meteorite](credit.md#shader-minerals-lib-09-crossed-metal-bands-in-an-etched-meteorite)
