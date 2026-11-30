# Repository protection

The default branch is `leviclef-20261129-232203`. Protecting it is a GitHub
repository setting; committing this document does **not** enable protection.
Only report protection as enabled after saving and verifying an active rule.

## Recommended starting rules

In GitHub, open **Settings → Rules → Rulesets → New ruleset → New branch ruleset**.
Name it `Protect default branch`, set enforcement to **Active**, and target the
default branch or the exact name `leviclef-20261129-232203`.

Enable **Restrict deletions** and **Block force pushes**. These protect branch
history while ordinary collaboration can continue through branches and pull
requests. Avoid an unnecessary bypass list.

Requiring pull requests is a useful next step. For a solo maintainer, do not
require a review count that nobody else can provide: authors cannot approve
their own pull requests. Add required reviews when reviewers are available.

## Required status checks

The development workflow is `Validate and build`, with jobs `host-tests` and
`android`. Let these checks run successfully before selecting their actual
reported names as required checks. Do not type guessed check names, or require
a development-only job on a branch whose workflow cannot produce that check.
The current default branch can still use an earlier `Build` workflow.

Required checks are a merge gate, not a statement of Minecraft runtime stability.
Keep experimental native/UI changes under review until the device scenarios in
[TESTING.md](TESTING.md) are checked.

## Verify the result

After saving, confirm that the ruleset is **Active**, targets the intended branch
and lists force-push/deletion protection. Recheck existing rules before adding
another: GitHub can apply multiple matching rulesets together.

Official reference: [About rulesets](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-rulesets/about-rulesets).
