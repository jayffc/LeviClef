# Surface food hunting regression — 1.6.10-dev

Native actor queries can report an animal through a cave ceiling. In 1.6.9,
surface readiness was latched once, target selection lacked a surface/visibility
check, and a lost animal could still be chased at its remembered position.

Surface hunts now recheck the player's sky clearance during target selection
and route planning. Losing clearance cancels the animal route and returns to
cave-exit planning. Candidate animals need current surface clearance, a nearby
height, and an unobstructed terrain sight line. A remembered animal position is
not chased after its current visible observation is lost; another candidate or
search region is tried instead. Nether hunts keep their dimension-specific
behavior.

Cave-exit excavation remains bounded and distinct from surface animal pursuit;
the HUD log distinguishes these route types. This change does not provide a
complete cave-exit solver. Local host execution was unavailable when this change
was prepared; use the associated GitHub Actions run for validation evidence and
its importable Android artifact. Device behavior remains unverified.

Regression cases exercise the production target-admission helper with an open
animal, a wall, a covered hunter, a covered animal, excessive height difference
and a leaf canopy. Existing native crafting/furnace code is unchanged.
