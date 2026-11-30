# Leaf-blocked wood routes — 1.6.11-dev

Wood acquisition may clear leaves that obstruct the planned route or a visible
support face. Named leaf blocks and legacy leaves/leaves2 are recognized as
breakable natural terrain. When no pickaxe is owned on the hotbar, early wood
routes use a leaf-only excavation budget instead of disabling all excavation.
Stone remains prohibited in that budget. Existing break permissions and hazard
checks remain required; every terrain cut still uses the verified executor.

Leaf blocks are not promoted to durable scaffold supports. Surface food hunts
retain their no-tunnelling rule; enabling leaf cuts for wood does not enable
terrain digging while following surface animals.

Production pathfinding regressions cover a leaf wall, prohibit a stone wall in
leaf-only mode, and verify that unrestricted later searches retain their normal
behavior. The package also includes the live surface-food targeting fixes from
1.6.10. See the associated GitHub Actions run for actual host/build evidence.
Device behavior remains unverified.
