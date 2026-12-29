# Working on WMOGE

Follow explicit owner instructions and approved project documentation. Use English for code, documentation, commits and issues. Apply the same conventions and CI requirements as for human contributions.

## Task scope

- Discussion and review are read-only unless edits are explicitly requested. For documentation tasks, update the relevant guides and leave implementation to a separate request. Prefer existing files and link to decisions instead of duplicating them.
- Keep detailed implementation plans, checklists and progress exclusively in GitHub Issues. Follow the [issue sizing rule](CONTRIBUTING.md#issues-and-milestones). Track one substantial, independently deliverable capability per implementation issue and use its checklist for smaller steps.
- Read the relevant code and [engineering handbook](docs/engineering.md). Follow the [architecture](docs/architecture.md), approved subsystem designs and [C++ style](docs/coding-style.md).
- Obtain owner approval of documented designs and an implementation issue before substantial development. Small fixes may proceed directly.
- Never introduce architectural decisions silently. Clarify significant ambiguities, challenge questionable assumptions and recommend a solution with trade-offs. Once the task and design are approved, complete routine implementation and validation independently.

## During work

- Implement large issues in focused, verifiable steps. Avoid speculative features, unnecessary abstractions or compatibility layers and unrelated refactoring. Stop and discuss design flaws or significant deviations with the owner.
- Respect [runtime performance and allocation contracts](docs/engineering.md#runtime-contract) in every implementation. Change schemas or generators instead of editing generated output. Obtain approval before adding dependencies or modifying vendored code.
- Follow [contribution rules](CONTRIBUTING.md). Preserve unrelated work, uncommitted edits and the Git index. Never stage, unstage, commit, push, switch branches or make destructive changes without explicit authorization.
- Obtain authorization before changing GitHub issues, pull requests, labels, milestones, releases or repository settings. Omit AI attribution, co-author trailers and AI-generated-by comments unless explicitly requested.
- Keep documentation synchronized with approved decisions and changes. Follow the [development guide](docs/development.md). Write unit tests only when explicitly requested or specified in the task or issue.

## Before reporting

Build and validate affected targets with repository presets and formatting rules where available. Remove temporary files you created. Report changes, verified results, skipped checks and unresolved problems. Never claim a build or test passed without verification. Keep replies concise, especially during design discussions and reviews.
