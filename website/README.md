# The kaiho.wav website

A plain static site: `index.html`, the clips in `audio/`, and the playable instruments in `instruments/`.

    python3 build.py . public                      make the copy that goes online
    python3 -m http.server 8080 -d public          look at it
    node test.cjs http://localhost:8080/           check it in a real browser

## How it goes online

1. A change to `website/` lands on `main`.
2. GitHub builds the site and runs `test.cjs` (see `.github/workflows/website.yml`).
3. Only if that passes, the `live` branch moves to the new version.
4. Cloudflare Pages watches `live`, builds it and puts it online.

Cloudflare settings (project `kaihowav`, address kaihowav.pages.dev): production branch `live`, root folder `website`, build command
`python3 build.py . public`, output folder `public`, no preview deployments. Until launch,
automatic production deployments are switched off too, so nothing goes online.

To undo a bad version, choose an earlier deployment in Cloudflare and roll back to it.

## Every plugin needs a demo

An effect gets before-and-after clips. An instrument gets something to play: put its `.wasm` in
`instruments/`, run `node mkinstruments.cjs instruments instruments.js`, and add its layout to `KIT`
in `index.html`.
