---
title: Rendering
parent: Design
nav_order: 3
---

# Rendering

<div class="niri-bar-diagram" markdown="0">
{% include diagrams/rendering.svg %}
</div>

When a module changes, each bar builds its widget tree again: a `window` holding three
`box` sections, holding a `label` per module (or `button`s for workspaces). Each label's
text comes from its format, rendered to markup and fitted to `min-length` and
`max-length`. The widget under the pointer is marked for `:hover`, and the stylesheet's
rules are applied, with specificity and inheritance.

**If that styled tree equals the one the bar is showing, nothing is drawn.** A CPU
module that ticks every second but shows the same number costs a comparison, not a frame.

Otherwise the bar picks a buffer the compositor has released (there are two per bar, in
one sealed `memfd`), converts the tree to buffer pixels for the output's scale,
measures the text, lays out the three sections, and paints:

- **Text.** Markup becomes runs of text with their attributes. Each run picks a face
  (family, weight, italic), whose TrueType outlines are rasterised with exact integer
  coverage and cached per glyph and size.
- **Boxes.** Backgrounds, gradients and borders are blended in premultiplied ARGB.
  Rounded corners use 4x4 samples per pixel. Opaque and empty pixels skip the blend
  arithmetic, and each colour is converted once per box, not once per pixel.

The buffer is attached, its damage marked, and the surface committed. When niri has
read it, a release event makes that buffer free for a later frame.
