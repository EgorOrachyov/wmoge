# Contributing to WMOGE

Use American English for code, comments, documentation, commits, issues and reviews. Follow the [Code of Conduct](CODE_OF_CONDUCT.md), [engineering process](docs/engineering.md) and [C++ style guide](docs/coding-style.md).

## License and contributions

Read [Section 7 of the license](LICENSE.md#7-contributions-and-ownership) before submitting work. You retain ownership and grant the Licensor rights to modify, distribute, commercialize and relicense intentional submissions, including under proprietary terms. Submit only work you are authorized to license on those terms. A public fork alone is not a submission.

Public collaboration forks are welcome. Keep notices intact, identify changes and follow the [fork and patch rules](docs/licensing.md#what-can-stay-private). Keep private game code separate from engine contributions.

## Contribution workflow

1. For substantial development, open or join an issue and obtain the owner's approval of the issue and documented design before implementation. Small fixes and documentation changes can proceed without an issue.
2. Follow the [branch rules](#branches-and-reviews), make one focused change and update relevant documentation.
3. [Validate the change](docs/development.md#quality-and-validation) and report the results. External contributors submit a pull request.

## Branches and reviews

- The owner works directly on `main` by default. AI assistants follow the same default unless explicitly directed otherwise. Assistants need an explicit request to commit or push.
- Other contributors must branch from `main`, use `feature-<name>` in lowercase kebab-case for every change and submit a pull request. Fork first if needed. Example branch names include `feature-memory-allocator` and `feature-fix-buffer-alignment`.
- Rebase a personal feature branch onto `main` before integration. Avoid rewriting shared history. Never force-push `main`.
- Use a [Conventional Commit](#commits) title for external PRs so it can serve as the squash commit subject. Follow the [PR template](.github/pull_request_template.md).
- Address review feedback. External PRs must pass build and formatting checks before merging. Squash merge by default, then delete the completed branch.
- Keep `legacy` frozen. Never commit generated documentation to a branch. CI [publishes the API reference](docs/development.md#api-reference) directly to GitHub Pages. There is no permanent development branch beyond `main`.

## Commits

Keep each commit to one logical change with its documentation and any requested unit tests. Keep unrelated work separate. Exclude WIP commits, temporary diagnostics and abandoned code from `main`.

Use Conventional Commits. The scope is optional. Reference a GitHub issue for substantial development tasks. Routine work can omit the reference.

```text
<type>(<scope>): <summary> (#<issue>)

<body>

<optional footer>
```

Keep the first line brief, aiming for at most 72 characters. Use an imperative verb, start the summary in lowercase and omit the final period. Leave one blank line before the details. Multiline bodies may use paragraphs or bullet points to explain motivation and implementation decisions. Use a closing footer only when the change completes the issue.

```text
docs: clarify the plugin directory layout
```

```text
feat(core): implement linear allocator (#101)

Support aligned allocations from a fixed memory block so frame data
can be reclaimed in one reset. Test alignment and exhaustion.

Closes #101
```

| Type | Use |
| --- | --- |
| `feat`, `fix` | New functionality, bug fix |
| `refactor`, `perf` | Restructuring that preserves behavior, performance improvement |
| `docs`, `style` | Documentation, formatting |
| `test`, `build`, `ci` | Tests or benchmarks, build or dependencies, automation |
| `chore`, `revert` | Maintenance, reversal of a change |

## Issues and milestones

Use [GitHub Issues](https://github.com/EgorOrachyov/wmoge/issues) for detailed implementation plans, checklists, dependencies and progress. Use milestones for demonstrable outcomes spanning systems, such as **First frame** or **Interactive scene**. No separate project board for now.

**One implementation issue should cover a substantial, independently deliverable capability.** For example, track the schema parser and generator together, with smaller steps in the issue checklist. Give the asset runtime and derived data cache separate issues because each has its own deliverable and acceptance criteria.

Title issues `[Area] Imperative summary`, for example `[Schema] Implement the schema parser and generator`. Capitalize the first word, use consistent area names and omit the final period.

Choose the appropriate [GitHub issue form](.github/ISSUE_TEMPLATE/). Include a summary and link relevant references when available.

| Form | Additional sections |
| --- | --- |
| `bug.yml` | Environment, steps to reproduce, expected and actual behavior |
| `feature.yml` | Motivation, requirements, proposed solution, acceptance criteria |
| `design.yml` | Feature sections plus alternatives and architectural impact |

Use the feature format or a short free-form issue for maintenance and infrastructure.

### Labels

Maintainers assign labels and milestones. Each substantial issue gets one type, one priority and at least one area.

| Type and color | Type and color |
| --- | --- |
| `type:feature` #238636 | `type:bug` #D73A4A |
| `type:improvement` #56D364 | `type:refactor` #8957E5 |
| `type:performance` #F0883E | `type:design` #1F6FEB |
| `type:research` #BC8CFF | `type:documentation` #54AEFF |
| `type:infrastructure` #57606A | `type:maintenance` #AFB8C1 |
| `type:test` #2DA44E | |

Use `priority:high` (#B60205) for critical or blocking work, `priority:medium` (#FBCA04) for planned work and `priority:low` (#C2E0C6) for optional or deferred work.

Use `area:<name>` labels (#BFDADC) for the affected areas.

| Group | Area names |
| --- | --- |
| Foundations and execution | `core`, `math`, `memory`, `di`, `platform`, `io`, `jobs`, `compression` |
| Data and content | `schema`, `reflection`, `serialization`, `assets`, `scene` |
| Graphics | `rhi`, `vulkan`, `rdg`, `render`, `shaders` |
| Runtime and systems | `ecs`, `world`, `runtime`, `animation`, `physics`, `audio`, `input`, `ui`, `scripting`, `plugins` |
| Development | `editor`, `tools`, `build`, `ci`, `docs` |

Additional labels are `blocked` (#B60205), `legacy` (#BFD4F2), `duplicate` (#CFD3D7), `invalid` (#E4E669), `wontfix` (#FFFFFF), `good first issue` (#7057FF) and `help wanted` (#008672).

### Ready and done

**Ready** means the purpose, requirements, dependencies and acceptance criteria are clear, relevant designs are approved, and labels and milestone are assigned.

**Done** means the requirements are met, the change follows the handbook, applicable tests and CI checks pass, documentation is current, temporary code is gone and the change is integrated into `main`.

## Releases

Track early development through Git history and milestones. Start Semantic Versioning (`MAJOR.MINOR.PATCH`) and Git release tags once a working product reaches an agreed functional milestone. The first release criteria and version remain open. Until then, `build-<name>` tags publish [SDK snapshots](docs/development.md#sdk-packages) as prereleases.
