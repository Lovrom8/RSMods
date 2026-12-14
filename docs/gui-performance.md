# Configurator performance rules

The configurator must stay light: no more than 15% of one CPU core in normal use (idle, hovering, scrolling, switching
pages), in both themes, with the animated background on. It often runs over Remote Desktop or under Proton, where Avalonia
draws on the CPU, so every redraw is paid in full. Measured on 2026-12-15: before these rules, opening the Mods page cost
122-133% of a core; after them 36%, and every idle page 3-12%.

## Rules

1. **Build a page once.** Keep page views attached between visits instead of letting a content template rebuild the visual
   tree on every navigation. Rebuilding the Mods page was the largest single cost.
2. **Build only what is visible.** Long lists use a virtualizing panel. Sections, editors and hidden presentations are
   created when they are shown, not up front.
3. **Animate little and briefly.** Hover feedback is an immediate colour change or a short fade; long transitions on many
   cards multiply the cost by every card under the pointer. Page entrance animations stay short. Reduce motion turns
   animations off; it never needs to be the fix for slowness.
4. **Background animation redraws only what moves.** At most 10 frames per second, only the changed cells invalidated,
   no frame when nothing visible changed, and paused while the window is inactive or minimised.
5. **Nothing allocates per frame.** No brushes, pens, formatted text or resource lookups inside `Render`; cache them and
   rebuild only when the theme, accent or scale changes.
6. **Effects cost the same in both themes.** A theme may change colours, not add layers, blur or bigger shadows.
7. **Measure before and after.** A performance change states its numbers: process CPU over a fixed interval with the window
   in the foreground, light and dark, background on and off, on Home, Mods (both views) and the changed page. Run the
   measuring GUI against a fixture game folder, never a live game, with crowd control off.

## Still above 15% (2026-12-15)

The Cards view of the Mods page: hovering about 24-28%, scrolling about 27%, opening about 36%. Next steps: virtualize
individual cards inside large sections, move hover effects to the compositor, and cheapen the page transition.
