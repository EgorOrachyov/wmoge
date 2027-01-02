# Animation

[Architecture](../architecture.md#runtime-layers) · [Simulation](simulation.md#animation-and-hit-shapes) · [Physics](physics.md#hit-shapes-and-ragdolls) · [Render geometry](render-geometry.md#deformation) · [ECS](ecs.md) · [Asset](asset.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`animation` chooses clips, blends them and calculates the pose of a character. It is an L3 runtime module under `engine/code/runtime/animation/` with the namespace `wmoge::animation`. It depends on `core`, `di`, `math`, `debug_draw`, `debug_ui`, `jobs`, `asset` and `schema`.

| Concern | Owner |
| --- | --- |
| Skeletons, clips, graphs, poses, IK | `animation` |
| Import and compression | Development module `animation_tools` |
| Components, rays for the feet, passing poses to other systems | [`simulation`](simulation.md) |
| Moving characters, hit shapes, ragdolls | [`physics`](physics.md) |
| Moving vertices | [`render`](render-geometry.md#deformation) |

| First version | Later | Not planned |
| --- | --- | --- |
| Clips, state graphs, blending | Motion matching | Simulated muscles |
| Root motion, events | Transfer between very different bodies | Movement by physics alone |
| Layers, aiming, IK, attachments | Faces and blend shapes | |
| Falling and getting up | Streaming long clips in parts | |
| Two characters in one animation | Physical reaction of single limbs | |

`animation` knows nothing about ECS, physics and rendering.

## Assets

| Asset | Extension | Contents |
| --- | --- | --- |
| `Skeleton` | `.wgskeleton` | Bones, parents, bind pose, [masks](#layers), [sockets](#attachments). At most 256 bones |
| `AnimationClip` | `.wganim` | Compressed movement, root motion, [events](#events) |
| `AnimationGraph` | `.wganimgraph` | [Parameters, states, transitions, layers](#graphs) |
| `PairedAnimation` | `.wganimpair` | [Clips of two characters](#paired-animations) |

- Skeletons and clips are imported from glTF and FBX with the importer of meshes.
- **Clips find bones by name.** Characters with the same skeleton share all clips.
- Clips move the root and hips, and only rotate all other bones. Lengths come from the skeleton, so tall and short characters can share clips.
- Bones have no scale. Cooking warns if a source contains one.
- [ACL](https://github.com/nfrechette/acl) compresses clips while cooking and reads them at runtime. The allowed error is 0.1 mm by default and can differ per clip.
- A clip is loaded as a whole.

### Skinned meshes

**The bind pose belongs to the skeleton.** A mesh names its skeleton in the import settings. Import puts the bones of the weights in the order of the skeleton, and reports a mesh that was bound in another pose.

Body, clothes and head can therefore share one pose and one [skin](render-geometry.md#deformation). They must be made on the same rig. `render` receives only final matrices and bounds.

## Graphs

```yaml
# nurse.wganimgraph, shortened
skeleton: nurse_skeleton
parameters: { speed: f32, is_alert: bool }
states:
  - { name: idle, clip: nurse_idle }
  - { name: walk, blend: speed, clips: { 0.6: nurse_shuffle, 1.4: nurse_walk } }
  - { name: turn, clip: nurse_turn, root_motion: true }
transitions:
  - { from: idle, to: walk, when: "speed > 0.1", time: 0.25 }
  - { from: turn, to: idle, when: finished }
```

- **Logic sets parameters, and the graph chooses clips.** Game code does not name walk cycles.
- A state contains one clip, a blend over one or two parameters, or a sequence.
- Conditions compare parameters and can be joined with `and`. `finished` means that the clip has ended. They are checked and translated while cooking.
- Transitions are tried in their order. The first one that fits is used.
- Blended walk and run clips are aligned by the phase of their steps, so feet do not slide between them.
- Files are written by hand until the editor in M09 offers a visual form.

### Single actions

```cpp
query.send(entity, PlayAction{.name = "pull_lever"_sid, .layer = "base"_sid});
```

Not every lever needs a state. An action plays over the states of its layer and ends by itself. `ActionFinished` reports the end, also after an interruption or failure, so a [script](scripting.md) never waits forever.

## Pose

Each character is calculated once per frame, in this order. Later steps correct earlier ones.

1. States, with their transitions
2. Layers
3. Single actions
4. Aiming
5. Looking
6. Hands and feet
7. Ragdoll, if active

### Transitions

**Inertial blending is the default.** The old state stops at once, and its difference to the new one fades out while keeping its momentum. Only one state is calculated. A transition can use a crossfade instead, which calculates both.

### Layers

| Kind | Effect | Example |
| --- | --- | --- |
| Base | Whole body | Walk, crouch |
| Override | Replaces the bones of a mask | Reload while walking |
| Additive | Is added on top | Breathing, limping, flinching |

- A graph has up to four layers. Each has its own states and a strength that logic can change.
- Masks belong to the skeleton and give each bone a strength, for a soft transition along the spine.

### Aiming and looking

- **Aiming** blends poses for up, down, left and right. A small correction of the spine then points the weapon exactly. If the target is too far to the side, the graph plays a clip that turns the character.
- **Looking** turns spine, neck, head and eyes toward a point, within limits and with a limited speed.
- Shots use the direction of the input, [never the bones](simulation.md#rules-for-game-code).

### Hands and feet

Arms and legs are solved as chains of two bones.

- **Feet:** two rays per character find the ground. The hips move down if a leg is too short. Feet in the air are not corrected.
- **Hands:** the second hand holds the weapon at a socket. Logic can also give a target, such as a door handle.

`animation` cannot cast rays. The calculation therefore has two halves, and `simulation` casts the rays between them in the same job.

## Root motion

| Movement | Leads | Reason |
| --- | --- | --- |
| Walk, run | **Character** | Reacts at once. The speed of the clip follows the real velocity |
| Attack, stumble, turn | **Animation** | The lunge must match the image. Walls still stop it |
| Vault, grab | **Animation, fitted to a target** | Hands must meet the edge |

- Cooking takes the root motion out of the clip. The state or action decides whether it is used.
- In `logic`, it becomes the wanted velocity in [`CharacterMovement`](physics.md#components). Physics carries it out, with any number of ticks.
- Fitting spreads the difference to the target over a marked part of the clip.
- A character at a wall stops walking in place, because the clip follows the real velocity.

## Events

```yaml
# In the .wganim file
events:
  - { time: 0.42, name: footstep, bone: foot_l }
  - { from: 0.55, to: 0.80, name: hit_window }
```

| Kind | Delivered as |
| --- | --- |
| Moment | [Message](ecs.md#messages) `AnimationEvent` with name, clip and bone |
| Time range | `is_active("hit_window"_sid)` of `AnimationState` |
| End of an action | Message `ActionFinished` with the reason |

- Events are found while time advances in `logic`. [Audio](audio.md#components) receives them in the same frame, logic in the next one.
- **Each event is sent exactly once**, also if a frame skips its time or a clip repeats.
- Of several blended clips, only the strongest one sends events. Otherwise, every step would sound twice.
- A time range that a frame skips completely counts as active for that frame.

## Attachments

A socket is a named, fixed place on a bone. An object with a `Parent` and a `BoneAttachment` stays at a socket of its parent, such as a weapon in a hand.

- It is drawn exactly in the hand. Its `Transform` is one frame old, because the pose is calculated after logic.
- Children of the object follow as well, such as the light of a weapon.
- To drop it, remove `Parent` and `BoneAttachment` and add a [dynamic body](physics.md#children). Logic gives it the velocity of the hand from `AnimationState`.

## Hits and falling

| Strength | Reaction |
| --- | --- |
| Light | Additive flinch in the direction of the hit |
| Medium | Stumbling clip with root motion |
| Heavy | Knocked down: ragdoll, then getting up |
| Deadly | Ragdoll |

Game code decides which reaction a hit causes.

- At the start, the joints of the ragdoll still follow the animation. This fades within 0.5 s, so bodies do not collapse like cloth.
- While knocked down, the character has the mode `Disabled`, and its position follows the hips.

**Getting up:**

1. The ragdoll rests, and game code allows it.
2. The character returns where its capsule fits. Otherwise it stays down and tries again.
3. A clip is chosen for lying on the back or on the front.
4. Inertial blending starts from the real pose, so nothing jumps.

## Paired animations

Used for a grab, a stealth kill or hiding in a locker. A `PairedAnimation` has two **roles**, each with a clip and its place relative to the other.

1. Logic asks to start with a partner.
2. Both must be free, and their capsules must fit at their places.
3. Both move there within 0.2 s in the mode [`Traverse`](physics.md#characters) and ignore each other's collision.
4. **Both use one clock**, so hands and throat stay together at any frame rate.
5. At a marked time, it can change to another pair, for example if the player breaks free.

- A role can be an object with a skeleton, such as the door of a locker. It needs no capsule.
- If a partner dies or disappears, the other one returns to its own states.
- [Saving is blocked](save.md#saving) until the end.

## Components

[`simulation`](simulation.md#components) adds these components. Their exact fields are settled with the implementation.

| Component | Purpose | Written by |
| --- | --- | --- |
| `Animator` | Graph of a character | Scene |
| `BoneAttachment` | Socket of the parent | Scene, logic |
| `AnimationParameters` | Up to 16 values for the graph, found by name | Logic |
| `AnimationTargets` | What to look at, aim at and reach for | Logic |
| `AnimationState` | State, action, active time ranges, root motion, velocity of hands | Animation |

- `MeshRenderer` also draws skinned meshes. They use the animator on their own entity or on their parent.
- Each animator has an `AnimatorHandle`, in a [companion component](ecs.md#storage) that scenes and saves never contain.

## Frame

| List | Group | Work |
| --- | --- | --- |
| `logic` | `wmoge.animation_logic` | Messages, states, time, root motion, events. No bones |
| `frame` | `wmoge.poses` | Poses, one job per character |
| `frame` | `wmoge.attachments` | Places of attached objects, then of all children for drawing |

- **Logic never depends on visibility.** An enemy behind a wall still attacks at the right moment.
- Poses are calculated for all characters, because [hit shapes](simulation.md#animation-and-hit-shapes) need them.
- While paused, `logic` does not run, so poses stand still.
- Edit worlds show the first frame of the default state. Preview worlds can advance time.

## Saving

Poses and states are not saved. After loading, the graph starts from the parameters that logic sets. Dead bodies use the [`RagdollPose`](physics.md#loading-and-saving). A character that was knocked down stands at its place.

## Debugging

The panel `Animation` shows a selected character.

| View | Shows |
| --- | --- |
| Graph | States, parameters, strength of layers, the last 64 transitions with their reasons |
| Skeleton | Bones, sockets, masks |
| Movement | Root motion compared with the capsule |
| Targets | Looking, aiming, hands, rays of the feet |
| Events | What was sent and when |

Shipping contains none of this.

## Settings

```text
struct AnimationSettings [settings("animation")] {
    max_animators:         u32 = 64;
    max_paired_animations: u32 = 8;
}
```

Limits change after a restart.

## Failures

| Problem | Result |
| --- | --- |
| Unknown clip, state, parameter, bone or mask in a graph | Cooking fails, with file and name |
| More than 256 bones, 4 layers or 16 parameters | Cooking fails |
| Mesh bound in another pose | Cooking fails |
| Clip without some bones of the skeleton | These keep their bind pose. Cooking warns |
| Graph or clip cannot be loaded | The character stands in its bind pose. One error |
| Unknown name in `PlayAction` | `ActionFinished` reports a failure. Error in Debug and Development |
| Limit reached | `OutOfCapacity`, and the log names the setting |
| Paired animation cannot start | The request reports the reason, and nobody moves |

## Memory and threading

- Storage for animators is reserved at startup. Poses live in frame scratch. A steady frame allocates nothing from the heap.
- Different characters are calculated at the same time. Each animator is written by one job only.
- Clips and graphs never change after loading and are shared.
- ACL uses our allocator, and only while cooking.

## Tests

- Transitions, masks and conditions
- Events at 30, 60 and 144 FPS, also at the end of a loop
- The same distance of root motion at every frame rate
- Paired animations stay together and end cleanly
- Compression within the allowed error
- No heap allocation in a steady frame

## Delivery

| Milestone | Contents |
| --- | --- |
| M10 | Skinned meshes. Skeletons and clips with the debug view |
| M10, after [characters](physics.md#delivery) | Graphs, root motion, components, then layers, IK, events and attachments |
| M10, after [ragdolls](physics.md#delivery) | Reactions to hits, falling and getting up |
| M10 | Paired animations |

Skinned meshes and clips depend on nothing else in M10.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| State graphs | Work with a few clips and are predictable. Large graphs become hard to read | Motion matching looks better but needs hours of recorded movement |
| ACL for clips, own blending | Good compression is hard to write, blending is not. Headers only, used by Unreal Engine | ozz-animation also blends but brings its own math, skeletons and containers |
| Inertial blending | One state to calculate, and movement keeps its momentum. Can overshoot after abrupt changes | Crossfades are simpler but cost twice and look softer |
| Character leads walking | Reacts at once and is easy to tune. Heavy movement needs good acceleration values | Root motion everywhere looks heavier but reacts later |
| Time in `logic`, poses in `frame` | Game rules do not wait for bones, and each pose is calculated once | Poses in logic give exact bones but run before physics |
| Only the strongest clip sends events | No double steps | Events of all clips need filters in every receiver |
| Single actions beside the graph | Graphs stay small | A state for each action is uniform but grows with the content |
| Bind pose in the skeleton | One pose for body and clothes. All must use the same rig | A bind pose per mesh allows any rig but needs separate matrices |
| 16 values in a component | Plain data that the ECS can check | A component generated per graph is typed but ties code to content |
| One clock for a pair | Contacts stay exact | Two animators started together drift apart after an interruption |
| Falling and getting up in the first version | Strong effect in a horror game. Needs ragdolls and room checks | Only death is simpler |

## References

- [Animation Compression Library](https://github.com/nfrechette/acl)
- [Realtime Math](https://github.com/nfrechette/rtm)
- [ozz-animation](https://github.com/guillaumeblanc/ozz-animation)
