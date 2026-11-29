# GLSL Studies examples

Sixteen standalone fragment studies from [gokayfem/glsl-studies](https://github.com/gokayfem/glsl-studies),
shipped as built-in Shady examples.

- Upstream commit: [`bda440a`](https://github.com/gokayfem/glsl-studies/commit/bda440a49f1601735a5247e66304b60281463c2d) (29 November 2026)
- License: MIT, copyright (c) 2026 Gökay Aydoğan. See [LICENSE](LICENSE).
- Third-party helpers: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) (David Hoskins, Inigo Quilez, and a public-domain note for Austin Appleby’s MurmurHash3).
- Per-shader research credits: upstream [credit.md](https://github.com/gokayfem/glsl-studies/blob/bda440a49f1601735a5247e66304b60281463c2d/credit.md). Each shader header also links to its entry.

The sources live next to Shady’s other examples as `examples/<slug>.glsl` and are
seeded on first run (and for existing libraries, as new examples). They are
Shadertoy-style ports of the original GLSL ES 3.00 studies:

- `uResolution` / `uTime` become `iResolution` / `iTime`, and `main` becomes `mainImage`.
- Helpers that originally read `gl_FragCoord` use a `shadyFragCoord` set at the start of `mainImage`.
- A few studies used uint literals above 2³¹−1. Those go through `shadyU32()` so they compile under Qt qsb’s GLSL 100 es target.
- `uOpen`, where present, is a constant `0.5`.

These are material studies, not shaders written for Shady. Some loop or run
continuously (water, rain); others gently rock a light or a view across a specimen.
