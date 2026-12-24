# Docs site

Hugo source for https://berlenga.dev/, deployed by `.github/workflows/pages.yml` on pushes to main.

- Pages: `content/` (one page per feature area in `content/features/`, ordered by `weight`).
- Images: `docs/media/`, served at `media/`; write `![alt](media/name.jpg)`. A clip is written the same way: `media/name.mp4`, with `media/name.jpg` beside it as its poster.
- Settings page: `site/tools/settings.py` builds `data/settings.json` from the feature lines and `doc/classes` (the deploy runs it; run it before a local preview).
- References: the table in `docs/REFERENCES.md` is shown on the References page.

Preview: `pip install hugo` then `hugo server -s site`.
