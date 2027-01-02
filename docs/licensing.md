# Using WMOGE

[WMOGE Source Available License 1.0](../LICENSE.md) · [Contributing](../CONTRIBUTING.md) · [Dependency audit](dependencies.md)

**Start building for free, including closed-source commercial games.** Sign a commercial agreement before the earlier of commercial release or monetization. Private commercial engine forks are prohibited throughout development and after launch. This guide summarizes the license. The license and any applicable written agreement control.

## Pricing and royalties

WMOGE is in development. Fees, royalty rates and thresholds have not been set. Once development is complete and pricing is published, you can lock in the published terms for a particular game at any time before commercial release or monetization. Contact [Egor Orachyov through the repository](https://github.com/EgorOrachyov/wmoge) and sign an agreement identifying the game, pricing version and duration. Keep the signed agreement. Pinning a source revision alone does not freeze a price.

If you need to launch before pricing is available, arrange a written deal first. No payments accrue for permitted development. No commercial launch rights are implied by the absence of a price list.

## When do I need an agreement?

| Activity | Terms |
| --- | --- |
| Evaluate indefinitely, hire a team, build privately and test internally | Free |
| Pitch a publisher, raise investment or accept a development grant | Free if it buys no product access, copies, distribution rights or benefits |
| Post trailers, open a wishlist page, release a free demo or run an unpaid beta | Free |
| Ship a completely free game | Free with credits and applicable notices |
| Accept preorders, sell early access or offer paid backer keys | Agreement before offering paid access |
| Launch with ads, subscriptions, purchases or paid DLC | Agreement before launch or enabling monetization, whichever comes first |
| Add monetization to a previously free game | Agreement before the change |
| Sell through a subscription catalog or license distribution rights | Agreement before the deal takes effect |

For example, a studio can develop for three years, show a trailer and run a free playtest without signing. If it opens preorders in April for a September launch, it must sign before preorders open in April.

## What can stay private?

| Activity | Terms |
| --- | --- |
| Keep game logic, assets and independently written game plugins private | Allowed, including for a commercial game |
| Mirror unmodified WMOGE for builds or cache compiled artifacts | Allowed |
| Keep a private experimental fork solely for noncommercial use | Allowed |
| Fork the public repository for collaboration or submit fixes from a company account | Allowed with notices and clear identification of changes |
| Debug locally or prepare an upstream contribution | Temporary changes allowed |
| Use a corrective patch submitted publicly upstream | Allowed while pending review or integration. Replace when integrated and stop private commercial use if rejected or withdrawn |
| Maintain a modified private engine branch or long-lived private patch stack for a commercial game | Prohibited, even before revenue or after signing a game agreement |
| Rebrand or sell a competing derivative engine | Prohibited |

[GitHub's terms](https://docs.github.com/en/site-policy/github-terms/github-terms-of-service) cover on-platform forking. [Forks of public repositories are public](https://docs.github.com/en/pull-requests/reference/forks). Keep unreleased game sources in a separate private repository and use the [external game workflow](development.md#workspace-and-external-games). Copying the engine to an unrelated repository does not change its license.

## Community activities

| Activity | Free under the license | Requires separate permission |
| --- | --- | --- |
| Teaching and media | Monetized tutorials, reviews, streams, books and recorded courses | Paid corporate training, client consulting or bundling the SDK |
| Donations | Voluntary support and honorary credits | Paid features, exclusive builds or cosmetics |
| Crowdfunding | Noncommercial projects with honorary recognition | Preorders, access rewards or financial returns |
| Research | Independent publishable research, including sponsored work | Confidential corporate research or exclusive sponsor rights |
| Portfolios and competitions | Showreels, game jams, prizes and scholarships | Commercial release of the resulting game |
| Contributions | Paid public upstream work under Section 7 | Private commercial engine integrations |

## What ships with a game?

For a free release, include only the compiled runtime needed by the game. Include the credit in [Section 3](../LICENSE.md#3-free-distribution) and the notices required by the components you distribute. Check the actual libraries, shaders, assets and fonts in each package. An editor or SDK distribution needs separate authorization. For a commercial release, follow your agreement as well as all applicable third-party terms.

Previous copies received under MIT retain their MIT permissions. Third-party components retain their own licenses. The dependency audit helps identify them and does not replace their license texts.
