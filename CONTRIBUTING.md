# Contributing to HeySticky

Thanks for helping make HeySticky better. Bug reports, ideas and pull requests are all welcome.

By taking part you agree to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Reporting a bug

The easiest way is from the Sticky itself: open **Settings → Report a bug**, hold the top button and say what went
wrong. Then, on the phone setup page, **Report a bug** opens a GitHub issue (or an email) with the details and the
Sticky's state already filled in. **Download log** there saves the crash log to attach.

If you open an [issue](https://github.com/TaDuy2005/heysticky/issues) yourself, please include:

- The firmware version (**Settings → About**).
- What you did, what you expected, and what happened instead.
- A photo of the screen, if it shows something wrong.
- The crash log, if there is one.

Please search the open issues first, in case it's already reported.

**Found a security problem?** Don't open an issue: report it privately as described in [SECURITY.md](SECURITY.md).

## Suggesting a feature

Check [ROADMAP.md](ROADMAP.md) first: it may already be planned. If not, open an issue that describes the problem
you want solved, not only the feature. HeySticky's screen is a dashboard: input comes from voice and the phone, not
typing on the Sticky.

## Pull requests

1. For anything larger than a small fix, open an issue first so we can agree on the approach.
2. Fork the repo and branch from `main`: `feature/<name>` for features, `fix/<name>` for bug fixes.
3. Set up and build as described in [Development](README.md#development). Always build with `tools/build.sh`.
4. Run the [tests](README.md#tests), and add one when you change a data format or a parser.
5. Test on a real reTerminal Sticky, and say in the pull request what you tested.
6. Open the pull request against `main`, with one change per pull request.

### Screens and text

- A new or changed screen needs a photo of it on the Sticky in the pull request.
- Every on-screen string has an English and a Vietnamese version (`TR("…", "…")` on the Sticky, `L('…','…')` on the
  phone pages). If you don't speak Vietnamese, leave the English in both and say so; it will be translated.
- Icons and fonts are generated: change the source in `tools/icons/` or `fonts/` and rerun `tools/make_icons.py` or
  `tools/make_fonts.py` rather than editing the generated headers.

### Commits

Write clear commit messages that say what changed and why, for example
`Sleep timer counts phone page use: 00c no longer sleeps as Done turns the hotspot off`.

## Questions

Open an issue. For a Code of Conduct concern, email
[heystickyreport@gmail.com](mailto:heystickyreport@gmail.com) instead.

## License

HeySticky is released under the [MIT license](LICENSE). By contributing, you agree your contributions are released
under the same license.
