# OpenQuatt PR glossary (English → maintainer's Dutch)

> Fork-only working document (branch `notes/pr-glossary`). Never include it
> in an upstream pull request.

Built on 2026-12-12 from jeroen85's own writing: 828 PR descriptions, ~1,050
issue/review comments, and the upstream `dev` docs (01f62c9). Counts are
"maintainer PRs+comments / upstream docs". Use the **Use** column in PR text;
code identifiers (`off_reentry_min_ms`, `RECOVERY`, …) stay as they are.

**Confidence.** A term he used only once or a few times (≤3 uses in his
Dutch texts, or a single source text) is low-confidence evidence: part of
his recent text may be LLM-written, so a rare word shows what got written,
not what he chose. Rows marked *(low)* are preferences: follow them when
nothing better fits, but don't enforce them as findings or rewrite text
over them. A 0-count "avoid" only counts as evidence when the "use" side
is well attested.

## Core control terms

| English concept | Use | Avoid | Evidence / example from his text |
|---|---|---|---|
| curve restart lock (`off_reentry_min_ms`, 5/8/10 min) | **herstartblokkade** (first mention: *profielgebonden herstartblokkade*); later mentions *de blokkade*; its duration: *de wachttijd* | herstartvergrendeling (0/0), vergrendeling (he reserves it for safety latches), blokkadetijd, profielpauze | docs `verwarmingsregeling.md` step 4: "Een waterzijdige stop kan een profielgebonden herstartblokkade activeren" |
| per-HP minimum off time | **minimum-uit-tijd** or *minimale uit-tijd* (both common; docs prefer the latter), also *minimale stilstand* | — | "Per HP geldt standaard 240 s minimum-uit-tijd vanaf bevestigde stilstand." |
| minimum runtime | **minimumlooptijd** (62/12) | minimale looptijd (9/7, acceptable but less common) | "Een normale stop kan worden uitgesteld door minimumlooptijd" |
| compressor still running after a stop decision (code: `runout`) — for any reason: minimum runtime, defrost, oil return | **compressoruitloop** (noun); verb: *nog doordraait* / *uitlopen*. Only when it really is the minimum runtime: *zijn minimumlooptijd afmaken* (user docs: *minimale looptijd afmaken*) | uitdraaien (0) | "tijdens de compressoruitloop in CM1", "lange compressoruitloop" (his PRs); #890 "tijdens uitlopen"; #997 "zijn minimumlooptijd op stand 1 afmaakte". Plain *uitloop/naloop* alone = pump run-on, so use the full *compressoruitloop*. *Afbouw* = compressor ramp-down after a stop command. |
| oil return | **olieretour** / oil return | oliecirculatie (0/0) | "zonder actief olieretoursignaal" |
| defrost | **ontdooien / ontdooiing** (also *defrost*) | — | both are common |
| extra heating by the boiler | **bijstook** (*door de ketel*) | bijverwarming (0; docs 1, only for electric heating) | bijstook and compounds 22; "De cv-kaart toont ook de reden waarom de bijstook wacht" |
| stop rule / stop condition (general) | **stopvoorwaarde**; a specific threshold is a **stopgrens** (e.g. *waterstopgrens*) | stopregel (1/0) | Beslislog columns: *Stopvoorwaarde*, *Waterstopgrens*, *Herstartgrens* |
| stop without a confirmed stop decision | **stop zonder bevestigd stopbesluit** | stille stop; *stop zonder stopbevestiging* (his *stopbevestiging* = hardware confirmed the compressor stopped) | docs: "een eerder genomen stopbesluit" |
| sustained supply shortfall | **aanhoudend aanvoertekort** | aanhoudende fout | docs: "het aanvoertekort aanhoudt" |
| control reset (`reset_control_()`) | **strategiereset** | regelreset (0/0) | "na boot/strategiereset" |
| reason code | **reason code** / **reden** | redencode, reden-code | "Vertaalt firmware-events en reason codes …" |
| cycling / alternating units | **pendelen** / *afwisselende starts* | heen-en-weer | "minder pendelen rond lage vraag" (docs) |
| outdoor temperature | **buitentemperatuur** / "buiten 9 °C" | Ta | Ta: 1/5 vs buitentemperatuur 54/63 |
| outdoor unit | **buitenunit** at first mention, then *unit* / HP1/HP2 | — | "de andere unit" is fine; user docs say *warmtepomp/pomp* |
| compressor level | **stand 1**, **compressorstand** | — | #997 "CM2 op stand 1"; F1… for specific frequency-table levels |
| second unit joining (Duo) | **bijschakelen** | — | docs "het bijschakelen van een stilstaande pomp" |
| priority of existing protections | "**blijven leidend**" / "**houden voorrang**" | — | "De water-, debiet- en incidentbeveiligingen houden voorrang." |

| curve control (the mode) | **stooklijnregeling** (27) or *Water Temperature Control* (40) | stooklijnmodus (0) | |
| PID output (0–1 in code) vs demand (0–20) | **PID-uitgang** for the 0–1 value; **PID-vraag** for the 0–20 demand | mixing the two | docs: "de begrensde PID-vraag" (0–20). Reviewer caught "PID-vraag van 0,346" (wrong scale) |
| sensor noise | **meetruis** / *ruis* | sensorruis (0) | |
| restart threshold/band | **herstartgrens** (32) | herstartband (0) | Beslislog column *Herstartgrens* |
| dates | **2026-12-09** (ISO, 43×) | "9 dec" (0) | "9 december" only 4× |
| gate (supervisory/curve gate) | **gate** | poort | gate 40 vs poort 10 (Dutch texts, code spans excluded; OQ-8 r4) |
| restart state (what a reset clears) *(low)* | **herstartstatus** | herstarttoestand (0) | 3 vs 0 (OQ-8 r4) |
| cold start / cold loop | **koude start** | koude lus (0) | 29 vs 0 (OQ-8 r4) |
| heat intent *(low)* | PR text: **heat-intent** (keep English); docs: **warmte-intentie** (his own term) | warmte-intentie in new PR text | PR/comment corpus: warmte-intentie 0, heat-intent 1; upstream docs: warmte-intentie in verwarmingsregeling.md step 4 (875e732e) and heating-strategy-development.md:55 (OQ-8 r5) |
| power limit (`power_cap`), its safe fallback | **vermogensbegrenzing**; the fallback: *veilige terugvalbegrenzing*; "cap" alone stays fine | vermogenscap (1/0), terugvalcap (0/0) | vermogensbegrenzing 10/3 (OQ-5 r5) |
| replay of logged data | **replay** | naspeling (0/0) | replay 51/20 (OQ-5 r5) |
| standby *(low)* | **standby** | stand-by in new PR text (his docs uses stay: verwarmingsregeling.md CM0, instellingen.md) | 63/12 vs 6/4 (OQ-5 r5) |
| consecutive levels | **opeenvolgende standen** | naburige standen (0/0) | opeenvolgende 23/1 (OQ-5 r5) |

## English he keeps in Dutch text (no need to translate)

Counted in his Dutch-language texts only (he switched to Dutch around PR #290;
1,198 Dutch texts). Code spans excluded.

| Term | Uses | Dutch alternative and its count |
|---|---|---|
| fail-closed | 130 | (none) |
| hold / holds | 122 | *vasthouden* 14 |
| cap / caps | 74 | *plafond* 34, *begrenzing* 137 (both fine) |
| setpoint | 400 | *gewenste temperatuur* 60 (user docs) |
| fallback | 328 | *terugval* 46 |
| defrost | 303 | *ontdooien* 217 (both fine) |
| dispatch | 149 | (none) |
| level | 139 | *stand* 140 (both fine) |
| unit | 138 | *buitenunit* 237, *ODU* 562, *warmtepomp* 486 (all fine) |
| cold review / review | 64 / 800 | *onafhankelijke review* 54 |
| replay | 63 | (none) |
| oil return / oil-return-… | 12 / 39 | *olieretour* 12 (both fine) |
| supply target | 26 | *aanvoertarget* 31, *aanvoerdoel* 22 |
| low-load | 23 | *laaglast* 12, *lage vraag* 14 |
| staging | 13 | *bijschakelen* 17 |
| debounce, deadband, anti-windup | 2–4 each | rare either way; fine |

Also kept: stooklijn, `RECOVERY`/`MAINTAIN`, hysterese, Beslislog,
mergevolgorde, warmtevraag, stopreden, praktijk, heat-intent, overshoot,
simulatie (for real offline simulations).

Rule of thumb: an English control term in a Dutch sentence is normal in his
writing. The problem is self-made Dutch compounds he never uses, not English.

## Testing section

| English | Use | Avoid |
|---|---|---|
| host tests | **hosttests** (195 vs 1) | host-tests |
| test run / experiment | **proef** (324×), *virtuele proef*, *replay*, *veldopname* | scenariotest |
| independent review | **onafhankelijke review** / *cold review* / *nacontrole* | — |
| passed | "… geslaagd" | — |
| asking for help | "Waar ik hulp bij kan gebruiken" (template: "waar je hulp bij nodig hebt") | "Hulp gevraagd:" |

## Style

- **Titles:** short imperative sentence ("Houd pompuitloop aan tot
  compressorstilstand", "Geef normale compressorstop 90 seconden"). A
  "Topic: …" prefix is only for series, and then an imperative follows.
- **Series:** number them as he does: "Topic n/m: …" (his #1084 "Tarieven en
  kosten 3/6: …"; also "[Tarieven 1/6] …", "Leren en voorspellen 1/3 - …").
  Commit subjects stay unnumbered.
- **Address:** *je* (informal singular). He never writes *jullie*.
- Short, factual sentences, little hedging. Name what stays unchanged
  ("… blijven ongewijzigd", "… behouden hun bestaande gedrag").
