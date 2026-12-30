# The kaiho.wav website

A plain static site: `index.html`, the clips in `audio/`, and the playable instruments in `instruments/`.

    python3 build.py . public                      make the copy that goes online
    python3 -m http.server 8080 -d public          look at it
    node test-pkg.cjs                              check the installer builder
    node test.cjs http://localhost:8080/           check it in a real browser

## How it goes online

1. A change to `website/` lands on `main`.
2. GitHub builds the site and runs the tests (see `.github/workflows/website.yml`).
3. Only if they pass, and every new website commit names its reviewer, the `live` branch moves to the new version.
4. Cloudflare Pages watches `live`, builds it and puts it online.

Cloudflare settings (project `kaihowav`, address kaihowav.pages.dev): production branch `live`, root folder `website`, build command
`python3 build.py . public`, output folder `public`, no preview deployments. Until launch,
automatic production deployments are switched off too, so nothing goes online.

To undo a bad version, choose an earlier deployment in Cloudflare and roll back to it.

## Review

Someone, or some agent, who didn't write a change reviews it before it is pushed. Each commit that
touches the website then ends with a line such as `Reviewed-by: Claude (review agent)`. Without it the
change stays off `live`. The line is a record, not proof, so only add it after a real review.

The line goes in the last paragraph of the message, together with any `Co-Authored-By:` lines and with no
blank line between them. For a pull request, put it in the merge or squash message, because GitHub's
default message doesn't have it.

If a change reached `main` without the line, review it, then add `Also-reviewed: <full commit id>` the
same way to the next website commit.

## Switching downloads on

Do this only once every plugin on the page is built, tested on a Mac and approved.

1. Put one component package per plugin, made with `pkgbuild`, in `downloads/`.
2. List them in `downloads.js` as JSON, using the names in `demos.js` and the size in megabytes:

       const DOWNLOADS = {
         "Dotto": { "file": "Dotto-0.1.0.pkg", "mb": 2.1 }
       };

The build stops if a plugin is missing from the list or a file isn't there. The browser joins the
chosen packages into one installer (`pkg.js`).

## Every plugin needs a demo

An effect gets before-and-after clips. An instrument gets something to play: put its `.wasm` in
`instruments/`, run `node mkinstruments.cjs instruments instruments.js`, and add its layout to `KIT`
in `index.html`.
