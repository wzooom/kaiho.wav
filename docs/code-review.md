# Code review

Every change is reviewed before it reaches `main`, by someone who didn't write it. For work done by
agents, that means a fresh agent that gets the diff and this page, not the author's explanation.
`.claude/agents/code-reviewer.md` is set up for this.

The order is: finish the change, run the checks, get the review, fix what it finds, then push or merge.
If the fixes are more than small ones, get them reviewed too.

## Checklist

**Safe for ears.** This comes first, and one failure here blocks the change.
- [ ] Nothing gets louder, and no limiter, fade, ceiling, starting volume or note cut-off is weaker or gone.
- [ ] No check is loosened, skipped or deleted to get a pass.

**Works.**
- [ ] It does what was asked, and nothing else changed by accident.
- [ ] It handles the awkward cases: empty, zero, very fast, stopped halfway, no network.
- [ ] A new behaviour has a check that fails without it.
- [ ] Plugin knobs, presets and ids stay compatible with songs people have already saved.

**Readable.** See [code-style.md](code-style.md).
- [ ] A newcomer could follow it without help: clear names, short functions, one statement per line.
- [ ] Comments explain why, and none are odd, chatty or stale.
- [ ] No dead code, copied blocks, or handling for things that can't happen.

**Efficient.**
- [ ] No work is repeated every sample or every frame that could be done once.
- [ ] No new download, library or service that isn't needed, and nothing that costs money.

**Fit to publish.** The repository is public.
- [ ] No passwords, keys, personal details or private links.
- [ ] Songs, samples, fonts and copied code are credited and allowed.
- [ ] Anything people can download can be tried on the website.

## Checks to run

    tools/lint.sh              formatting, every change
    make check-all             plugin, core or tools changes
    tools/window_check.py      core/plugin changes: clicks every menu and switch
    WASI_SDK=<folder> make web plugin, core or web changes
    node website/test.cjs      website changes (see website/README.md)

## Recording the review

End the commit message, or the merge commit of a pull request, with a line naming who reviewed it:

    Reviewed-by: Claude (code-reviewer agent)

It goes in the last paragraph, with any `Co-Authored-By:` lines and no blank line between them. Website
changes without it are kept off the live site.

In a pull request, also say what the reviewer checked and what was fixed. Never add the line without
a review. If a review finds something that is left as it is, say so and why.
