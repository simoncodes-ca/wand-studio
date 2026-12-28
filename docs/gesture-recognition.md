# Gesture recognition

The C6 projects wand motion into a two-dimensional trace and compares its shape with spell templates. The default matcher handles straight strokes and corners. A fallback treats a nearly straight path as one stroke when small bends split the path. [Matcher implementation](../c6/src/GestureMatcher.cpp)

## Cast for practice

1. Start with the wand already in position. Place your thumb on top and your index finger underneath.
2. Adjust your grip until Studio shows all four touch inputs active. The exact pad locations under the shell remain unverified.
3. Draw the gesture and release your grip. For Protego, make one straight downward stroke and release before raising the wand again.

The four indicators show whether Studio received the wand's grip inputs. The wand's manufacturer also describes the thumb-and-index grip. [Casting instructions](https://checkout.harrypottermagiccasterwand.com/pages/cast-spells-with-the-magic-caster-wand) · [Built-in gesture reference](https://github.com/eigger/hass-magic-caster-wand/blob/master/docs/images/default_spell.png)

## Interpret the result

| Source | What it means | Observations |
| --- | --- | --- |
| Wand firmware | The wand recognized a built-in gesture and sent a spell name over Bluetooth. | Computer-side tests received Nox, Protego, and Serpensortia. |
| C6 matcher | The board classified live motion against its templates. | Studio logged live Protego and Lumos matches. |

Early Protego attempts sometimes included a short extra segment or fell outside the 20-degree direction tolerance. The revised matcher produced repeated Protego matches on hardware. The score represents template fit. It has no probability interpretation.

## Measure broader coverage

The spellbook is a reference catalog. The default matcher has 23 segment templates, and many catalog entries need labeled casts or verified gesture references. The experimental matcher can use curved sample templates. The [gesture lab guide](../gesture-lab.md) records replay metrics, hardware evidence, and the distinction between illustrated and tested spells.
