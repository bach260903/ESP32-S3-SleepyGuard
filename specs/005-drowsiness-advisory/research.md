# Feature 005 research: drowsiness rules from biology and driving behaviour

Compiled 2026-12-19 by a research agent for D-021 from sources fetched online (links below). Items marked UNVERIFIED were not confirmed in a fetched source; thresholds marked "my estimate" are proposals, not published numbers. The device settings chosen from this are in `main/bringup_config.h` and `docs/DECISIONS.md` D-021.


## 1. PERCLOS (P80)
- PERCLOS is the share of time the eyes are ≥80 % closed, usually per 1-min window.
  - Dinges 1998 (NHTSA DOT HS 808 762) found it the most valid of the devices tested, with r = 0.875 against PVT lapses. All devices did better over 20 min than over 1 min. https://rosap.ntl.bts.gov/view/dot/2518/dot_2518_DS1.pdf
- Thresholds in use:
  - The CMU/FMCSA truck system offered 8 %/1 min, 10 %/2 min and 12 %/3 min. The typical range is 5–15 %. https://publications.ri.cmu.edu/storage/publications/pub_files/pub4/ayoob_ellen_m_2005_1/ayoob_ellen_m_2005_1.pdf
  - AAA 2018 (SHRP2, 701 crashes) counted a driver as drowsy at PERCLOS ≥12 % in the 1–3 min before the crash. On that basis drowsiness was in 9.5 % of crashes, against 1.4–2.4 % in official statistics. https://aaafoundation.org/research/prevalence-drowsy-driving-crashes-estimates-large-scale-naturalistic-driving-study/
- Caveats:
  - Glasses, head turns and reflections break measurement, and PERCLOS is weak at moderate drowsiness (Abe 2023). https://pmc.ncbi.nlm.nih.gov/articles/PMC10108649/
  - A truck field test had "a high number of false alerts", partly because mirror glances counted as closures (DOT HS 811 117). https://www.nhtsa.gov/sites/nhtsa.gov/files/811117.pdf
- **UNVERIFIED:** a published 15 % "very drowsy" level.

## 2. Blinks
- Normal blinks last 100–400 ms, at about 17/min. Closures over 1 s are classed as microsleeps. https://en.wikipedia.org/wiki/Blink
- Average blink rate over ≥3–5 min. Blink duration rises with KSS, but each driver's baseline differs, so a per-driver baseline is needed. https://pmc.ncbi.nlm.nih.gov/articles/PMC5289990
- Cut-offs from studies:
  - Soleimanloo 2019: https://pmc.ncbi.nlm.nih.gov/articles/PMC6760410
    - After 32–34 h awake, blink duration rose by only 65 ms.
    - A mean of 426 ms predicted early termination of the drive.
    - JDS (Optalert) 4.5 is cautionary and ≥5 critical. The top 5 % of JDS gave 31× the odds of leaving the lane.
  - Ftouni 2013: 658 ms gave 71 % sensitivity and 71 % specificity for PVT lapses. https://pmc.ncbi.nlm.nih.gov/articles/PMC4418540
  - Alvaro 2016: closures ≥1 s went from 0 to 34 s/h by 23 h awake, and their frequency correlated with crashes at r = 0.43. https://pmc.ncbi.nlm.nih.gov/articles/PMC4957187
- Longer windows are more accurate: 71 % at 5 s vs 94 % at 60 s (Massoz 2018). https://pmc.ncbi.nlm.nih.gov/articles/PMC6165048
- AVR is not usable: at 15–20 fps a lid closure spans only 1–2 frames.
- **UNVERIFIED:** Seeing Machines and Smart Eye long-blink rules.

## 3. Microsleep and head nod
- Euro NCAP defines microsleep as a 1–2 s closure, sleep as ≥3 s and an unresponsive driver as ≥6 s (see §5).
- Compared with KSS 5, simulator accident risk is 28× at KSS 8 and 185× at KSS 9 (Ingre 2006). https://research.manchester.ac.uk/en/publications/subjective-sleepiness-and-accident-risk-avoiding-the-ecological-f/
- Head drop is a late sign. It came before only 30 % of near-crashes and did not predict microsleeps, so drivers should stop before it happens (Anderson 2023). https://pmc.ncbi.nlm.nih.gov/articles/PMC10636256/
- **UNVERIFIED:** the share of crashes preceded by a microsleep.

## 4. Time on task and circadian dips
- UK Highway Code rule 91: take ≥15 min every 2 h and avoid driving 00:00–06:00. https://www.gov.uk/highway-code/rules-for-drivers-and-motorcyclists-89-to-102
- Sleep-related crashes peak around 02:00, 06:00 and 16:00, and are 16–20 % of crashes on major roads (Horne & Reyner 1995). https://pmc.ncbi.nlm.nih.gov/articles/PMC2548939
- In trucks the safety-critical event rate was 29 % lower in the hour after a ≥30-min break (Blanco 2011). https://rosap.ntl.bts.gov/view/dot/131/dot_131_DS1.pdf
- Crash rate rises with less sleep: ×1.9 at 5–6 h, ×4.3 at 4–5 h and ×11.5 under 4 h, against ≥7 h (Tefft 2016). https://aaafoundation.org/acute-sleep-deprivation-risk-motor-vehicle-crash-involvement/

## 5. Regulation
- **Euro NCAP 2023:** https://cdn.euroncap.com/media/77301/euro-ncap-assessment-protocol-sa-safe-driving-v102.pdf
  - drowsy = KSS 7 at the latest
  - microsleep = a 1–2 s closure after drowsiness has built up
  - sleep = closure >3 s
  - warning = visual plus audible and/or haptic, immediately
  - up to 30 min may be used as a baseline
  - raised sensitivity stays on until the next ignition cycle
- **Euro NCAP 2026:** https://www.euroncap.com/media/91704/euro-ncap-protocol-safe-driving-driver-engagement-v11.pdf
  - KSS >7, from 50 km/h, learning period ≤10 min
  - microsleep and sleep warnings must feel more urgent
  - the driver cannot adjust sensitivity
- **EU DDAW (2021/1341):** https://eur-lex.europa.eu/eli/reg_del/2021/1341/oj/eng
  - must warn at KSS ≥8
  - active 65–130 km/h
  - sound at 50–90 dB and 200–8000 Hz
  - warnings may intensify until acknowledged
  - passes with >40 % sensitivity

## 6. What actually alerts a drowsy driver
- Staged alerts cut drowsy lane departures more than single alerts; haptic and audio-visual worked equally; none raised felt alertness (Gaspar 2017). https://rosap.ntl.bts.gov/view/dot/62932/dot_62932_DS1.pdf
- The waking effect lasts about 3–5 min, and repeating the alert does not help, so the alarm should mean "take a break". https://pubmed.ncbi.nlm.nih.gov/19068302/
- Sound design (Patterson 1989): https://www.ioa.org.uk/system/files/publications/RD%20PATTERSON%20GUIDELINES%20FOR%20THE%20DESIGN%20OF%20AUDITORY%20WARNING%20SOUNDS.pdf
  - set the sound 15–25 dB above cabin noise
  - use soft onsets, to avoid startle
  - start moderate and ramp up
  - above 85 dB the sound becomes aversive
- False alarms cut trust from 3.3 to 2.5 and the response rate from 82 % to 35 % (Lees & Lee 2007). https://user.engineering.uiowa.edu/~csl/publications/pdf/Lees%20Lee%202007.pdf

## 7. Combination rules in the literature
Euro NCAP makes the microsleep threshold depend on drowsiness already built up; CMU raises sensitivity after each warning. **UNVERIFIED:** any published vendor rule with numbers.

## Proposed rules for the device
**Preconditions**
- Count only frames where the face is frontal and both eyes are visible.
- Pause the windows if more than 30 % of frames are invalid.
- Take a per-driver baseline from the first 10 min.
- Treat "rest" as the driver leaving the driving posture for ≥15 min.

| # | Inputs / window | Threshold | Level → warning | Confidence |
|---|---|---|---|---|
| R1 | PERCLOS P80, 3 min | ≥12 % | L1 advisory: chime and voice, at most once per 5 min | Medium: AAA and CMU cut-off; not validated on this camera |
| R2 | Mean blink duration, 5 min (≥10 blinks) | ≥ baseline + 100 ms, or ≥400 ms | L1 | Low–medium: based on the 426 and 658 ms cut-offs; +100 ms is my estimate |
| R3 | One continuous closure | ≥1.5 s; ≥1.0 s if an L1 fired in the last 30 min | L2: urgent tone and voice "Stop and rest" | Medium: Euro NCAP 1–2 s; tune on own data |
| R4 | Closure, optionally with head drop | ≥3 s, or ≥2 s with head drop | L3: continuous loud alarm until eyes are open ≥1 s | High: Euro NCAP sleep >3 s |
| R5 | Events, 15 min | ≥2 R3 events, a repeat L1, or PERCLOS(3 min) ≥15 % | Persistent L2: "Signs of sleep deprivation — not fit to drive, pull over and rest 15 min"; repeat every 2–3 min until rest; keep thresholds one step lower for the rest of the trip | Medium: alarms help only 3–5 min; 15 % is my estimate |
| R6 | Driving time since boot or last rest | ≥2 h | L0 break prompt; R1 drops to 10 % | High for the guideline; medium for the step |
| R7 | Clock (needs RTC) | 00–06 h or 14–16 h | R1 drops to 10 %/3 min | Medium |
| R8 | Head drop alone | — | No alarm; use only to confirm R4 | Medium: Anderson 2023 |

**Warning ladder:** L1 is quiet and given once. L2 is voice plus a tone ramping to 15–25 dB above cabin noise. L3 runs continuously. Stay within 50–90 dB, and let no one turn sensitivity down. Every L2/L3 message tells the driver to stop.

**No speed input:** Euro NCAP and DDAW only run above 50–70 km/h, so this device may alarm when the car is parked. Require sustained signs and a stable driving posture before alarming.
