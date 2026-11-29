---
title: Editing these docs
nav_order: 99
---

# Editing these docs

This site is the Markdown in [`docs/`](https://github.com/seamanticus/niri-bar/tree/master/docs),
published by GitHub Pages with the [Just the Docs](https://just-the-docs.com) theme.
Editing a `.md` file and pushing to `master` updates the site within a minute or two.

## Turning it on (once)

In the repository on GitHub: **Settings, Pages, Build and deployment**:

- Source: **Deploy from a branch**
- Branch: **master**, folder **/docs**

The site appears at `https://seamanticus.github.io/niri-bar/`.

## A page

Each page starts with a few lines of front matter that place it in the sidebar:

```markdown
---
title: Battery
parent: Modules
nav_order: 5
---

# battery
```

- `nav_order` sorts the sidebar.
- `parent` nests a page under another page's `title`.
- `{% raw %}[text]({% link page.md %}){% endraw %}` links to another page; the build fails
  if the page does not exist, so links cannot rot.

## Previewing locally

```sh
cd docs
bundle init && bundle add jekyll just-the-docs jekyll-remote-theme
bundle exec jekyll serve      # http://localhost:4000/niri-bar/
```

This is optional: GitHub builds the site itself.
