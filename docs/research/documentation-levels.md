# Deep Research: Writing layered technical documentation

Research date: 2026-11-28. Depth: thorough (Firecrawl search and scrape, about
40 sources). All scraped text was treated as data. This report extends
`documentation-practices.md` (2026-11-27) with the three-level split.

## Executive Summary

Writing for three audiences at once means answering two separate questions. The
first is what kind of document a page is. Diátaxis answers that with four
types: tutorial, how-to guide, reference and explanation. The second is who is
reading and what they already know. Diátaxis says almost nothing about that
second question
([Romero 2026](https://d-romero.com/blog/what-diataxis-is-missing/)). The
evidence points to treating audience tier as its own axis that sits above the
four types. When the gap between two audiences is wide enough that one needs
material the other would find useless or condescending, split by audience first
and by type second. Learning research supports the split. Guidance that helps
novices actively slows experts down (the expertise reversal effect,
[Kalyuga 2007](https://link.springer.com/article/10.1007/s10648-007-9054-3)). A
page written "for the middle" serves "an audience that doesn't exist"
([Hall 2026](https://medium.com/the-comprehension-engineer/how-to-write-for-two-audiences-at-once-6293633eeb51)).

At the sentence level, the plain-language sources agree to a striking degree,
and they publish numbers. GOV.UK says to split sentences over 25 words and keep
paragraphs to 5 sentences or fewer. The UK Home Office recommends a reading age
of 9 _even for specialist audiences_. The US Federal guidelines ask for one
idea per sentence and one topic per paragraph, opened by a topic sentence, and
they warn against noun strings longer than three words. Google and Microsoft
add second person, active voice, front-loading, and no "simply" or "please
note". Specialists do not object: 80% of readers in a legal-language study
preferred plain English, and the preference grew as the issue got more complex
([GOV.UK](https://guidance.publishing.service.gov.uk/writing-to-gov-uk-standards/writing-guidelines/clear-language/)).
Two findings matter most for the lay tier. First, defining jargon does not undo
the harm it does. Hover-over definitions made no difference to how hard readers
found the text or how much it put them off science
([Shulman et al. 2020, via OSU](https://news.osu.edu/the-use-of-jargon-kills-peoples-interest-in-science-politics/)).
Second, jargon makes weak explanations _feel_ more satisfying to lay readers
while making them harder to understand
([Cruz & Lombrozo 2025](https://www.nature.com/articles/s41562-025-02227-0)).
So the lay tier must write around technical terms rather than gloss them.

For the science tier, the research favours starting concrete and fading to the
abstract
([Fyfe et al. 2014](https://link.springer.com/article/10.1007/s10648-014-9249-3)).
It also favours analogies that state where they stop working
([Springer encyclopedia entry on analogies](https://link.springer.com/rwe/10.1007/978-94-007-2150-0_89)).
A moon-phase project has a well-documented target here: the belief that phases
come from Earth's shadow is common among adults and hard to dislodge
([LPI summary of Kavanagh et al. 2005; Trundle et al. 2002](https://www.lpi.usra.edu/education/workshops/unknownMoon/Wednesday/MoonPhasesEducationalResearch.pdf)).
For "humanizing" prose, Wikipedia's
[Signs of AI writing](https://en.wikipedia.org/wiki/Wikipedia:Signs_of_AI_writing)
is the most detailed public catalogue. It warns that the signs only mean
something in combination and that the word lists change with each model
generation. The opposite failure, dense engineer prose with stacked nouns and
nested asides, is just as well documented
([MIT Mayfield Handbook](https://www.mit.edu/course/21/21.guide/stacked.htm),
[Federal PLG](https://ies.ed.gov/rel-central/2025/01/federal-plain-language-guidelines)).
The main risk of splitting by tier is the same fact copied into three places
and drifting apart. The fix is single-sourcing the shared facts, which this
project already does for its Kconfig, constants and partition tables.

## Key Findings

1. **Diátaxis classifies documents by the reader's mode, not by the reader.**
   The compass asks two questions: is this action or cognition, and is it
   acquisition (study) or application (work)? Those give four types
   ([diataxis.fr/compass](https://diataxis.fr/compass/),
   [start-here](https://diataxis.fr/start-here/)). Neither question asks what
   the reader already knows. Romero calls this a missing "recipient design"
   step. He proposes a "documentation brief" that sets a register for each
   audience and makes a fork decision: "the documentation forks by audience
   _before_ it forks by type"
   ([Romero](https://d-romero.com/blog/what-diataxis-is-missing/)).
2. **Diátaxis tells you not to build empty four-quadrant scaffolds.** "It
   certainly does not mean that you should create empty structures for
   tutorials/howto guides/reference/explanation with nothing in them. Don't do
   that." The structure should grow from small improvements, each published as
   soon as it is done
   ([How to use Diátaxis](https://diataxis.fr/how-to-use-diataxis/)). For three
   tiers, this means each tier holds only the types it actually needs.
3. **Explanation in tutorials should be minimal and link out.** Diátaxis
   recommends the shortest possible explanation in place ("Here, we use HTTPS
   because it's safer"), followed by a link to the in-depth page
   ([start-here](https://diataxis.fr/start-here/)). This is progressive
   disclosure written as a rule for text.
4. **Progressive disclosure works best with two levels and strong "information
   scent".** NN/g: hypertext is a natural form of progressive disclosure.
   Designs with more than two disclosure levels "typically have low usability".
   The link to the next level must say plainly what the reader will find there
   ([Nielsen 2006](https://www.nngroup.com/articles/progressive-disclosure/)).
   This is UI research, so applying it to docs is an inference. It still argues
   for three parallel entry points, each one or two levels deep, rather than a
   chain that runs three levels deep (A, then B, then C).
5. **Writing one page for mixed expertise hurts both groups.** The expertise
   reversal effect: support that helps low-knowledge learners loses its value,
   or becomes a burden, for high-knowledge learners
   ([Kalyuga 2007](https://link.springer.com/article/10.1007/s10648-007-9054-3)).
   The MIT Mayfield handbook advises separate documents per audience where
   possible, an executive summary in plain language, and heavy technical
   material moved to appendices
   ([MIT mixed audience](https://web.mit.edu/course/21/21.guide/mixed.htm)).
6. **Plain-language rules come with numbers.**
   - GOV.UK: split sentences over 25 words, at most 5 sentences per paragraph,
     plain words ("buy", not "purchase"), avoid words ending in -ion and -ment,
     explain specialist terms the first time you use them
     ([GOV.UK clear language](https://guidance.publishing.service.gov.uk/writing-to-gov-uk-standards/writing-guidelines/clear-language/)).
   - UK Home Office: aim for a reading age of 9 "even if you are writing for a
     specialist audience". Avoid acronyms, and define any you keep
     ([Home Office](https://design.homeoffice.gov.uk/accessibility/written-content/readability)).
   - US Federal Plain Language Guidelines: one idea per sentence, short
     paragraphs with one topic each, topic sentences that let a skimmer follow
     the argument, active voice, present tense. Avoid noun strings ("once you
     get past three, the string becomes unbearable") and verbs turned into
     nouns
     ([Federal PLG 2011](https://ies.ed.gov/rel-central/2025/01/federal-plain-language-guidelines),
     [digital.gov](https://digital.gov/guides/plain-language/writing)).
7. **The developer style guides add voice rules.**
   - Google: second person, active voice, conditions before instructions,
     sentence-case headings. Avoid "please note", "at this time", "simply",
     "it's easy", "let's", exclamation marks and figurative language
     ([Google highlights](https://developers.google.com/style/highlights),
     [tone](https://developers.google.com/style/tone)). For jargon: write
     around the term if you can. If it appears once, describe it in plain
     words. If it recurs, define it in parentheses on first use or link a
     trusted definition
     ([Google jargon](https://developers.google.com/style/jargon)).
   - Microsoft: "Get to the point fast. Lead with what's most important.
     Front-load keywords for scanning"
     ([MS top 10](https://learn.microsoft.com/en-us/style-guide/top-10-tips-style-voice),
     [scannable content](https://learn.microsoft.com/en-us/style-guide/scannable-content/)).
   - Python devguide: respect the reader's intelligence, do not talk down.
     "More documentation is not necessarily better documentation." Avoid
     "experts only" value judgements
     ([Python style guide](https://devguide.python.org/documentation/style-guide/)).
8. **Defining jargon is not enough for lay readers.** In a study of 650 adults,
   jargon lowered interest in science and readers' sense that they were good at
   it. Hover definitions "had no effect" on how difficult readers found the
   text
   ([OSU on Shulman et al. 2020, J. Lang. Soc. Psychol.](https://news.osu.edu/the-use-of-jargon-kills-peoples-interest-in-science-politics/)).
   Across 9 experiments with 6,698 people, jargon made explanations _more
   satisfying_ but _less comprehensible_, because readers assumed the terms
   filled gaps in the explanation
   ([Cruz & Lombrozo 2025, Nat Hum Behav 9:2038](https://www.nature.com/articles/s41562-025-02227-0)).
   For the lay tier, glossary tooltips do not fix the problem. For the science
   tier, the second study is a warning that a term can hide a missing step in
   the argument.
9. **The curse of knowledge is the root cause.** The term comes from Camerer,
   Loewenstein and Weber (1989). Newton's 1990 tapping study is the classic
   demonstration: people who tapped out songs badly overestimated how many
   listeners would recognise them
   ([Wikipedia](https://en.wikipedia.org/wiki/Curse_of_knowledge)). Google's
   technical-writing course frames it as "good documentation = knowledge and
   skills your audience needs − your audience's current knowledge and skills"
   ([Google Tech Writing One: Audience](https://developers.google.com/tech-writing/one/audience)).
10. **Concrete first, then fade to the abstract.** Fyfe et al. recommend
    "beginning with concrete materials and then explicitly and gradually fading
    to the more abstract". The concrete stage builds memorable images that
    learners can fall back on when the symbols stop meaning anything to them
    ([Fyfe, McNeil, Son & Goldstone 2014](https://link.springer.com/article/10.1007/s10648-014-9249-3)).
    Well-designed analogies "build conceptual bridges", and research-based
    models such as Glynn's Teaching-With-Analogies include saying where the
    analogy breaks down
    ([Springer encyclopedia](https://link.springer.com/rwe/10.1007/978-94-007-2150-0_89)).
    The specific TWA steps come from the entry's cited literature, not from the
    scraped abstract.
11. **Moon phases have a known misconception to address head-on.** "In the most
    prevalent misconception, children and adults confuse the explanations for
    phases and eclipses by assuming that lunar phases occur when the Moon
    enters the Earth's shadow". Inquiry-based teaching brought 76% of trainee
    teachers to a scientific understanding, but some later drifted back to the
    old idea
    ([LPI research summary](https://www.lpi.usra.edu/education/workshops/unknownMoon/Wednesday/MoonPhasesEducationalResearch.pdf),
    [IOP Spark](https://spark.iop.org/some-students-confuse-eclipse-ideas-phases-moon)).
    Related misconceptions: the Moon makes its own light, and the two
    hemispheres see different phases, when in fact they see the same phase
    upside down
    ([Science Learning Hub](https://www.sciencelearn.org.nz/resources/2466-the-moon-and-its-misconceptions)).
12. **Real layered examples exist.**

- NASA spans tiers on separate sites.
  [Space Place](https://spaceplace.nasa.gov/moon-phases/en/) opens with a
  bolded "**The Short Answer**" and the eight phase names.
  [NASA Science](https://science.nasa.gov/moon/moon-phases/) uses captioned
  facts ("Moonlight is actually reflected sunlight").
  [Wikipedia's Lunar phase](https://en.wikipedia.org/wiki/Lunar_phase) gives
  the illuminated fraction (1 − cos θ)/2 in terms of elongation.
- Django's front page opens with "How the documentation is organized"
  ([Django](https://docs.djangoproject.com/en/5.2/)).
- Astropy separates narrative docs (tutorial-like overviews) from numpydoc API
  docstrings
  ([Astropy docguide](https://docs.astropy.org/en/latest/development/docguide.html)).
- Stripe keeps guides and reference on separate surfaces, because "most API
  docs try to serve both readers on the same page" and fail both
  ([WriteChoice teardown](https://writechoice.io/blog/best-api-documentation-stripe-teardown),
  a secondary source).

13. **AI-sounding prose has a catalogue of signs, each weak on its own.**
    Wikipedia's list
    ([Signs of AI writing](https://en.wikipedia.org/wiki/Wikipedia:Signs_of_AI_writing)):

- Puffed-up significance: "stands as a testament", "pivotal role", "evolving
  landscape".
- Shallow trailing _-ing_ clauses: "highlighting…", "ensuring…", "fostering…".
- Dodging plain "is": "serves as", "functions as", "boasts".
- Negative parallelisms: "not just X, but Y".
- The rule of three.
- Chatbot phrases left in: "I hope this helps".
- Wrap-up sections: "In summary", "Overall".
- Formulaic em dashes.
- Elegant variation, i.e. swapping synonyms to avoid repeating a word.
- Hedging about what sources exist.
- Vocabulary that changes with each model generation: "delve", "tapestry",
  "underscore" and "pivotal" in the 2023 to 2024 era, then "enhance",
  "showcasing" and "highlighting", and in 2026 "leverage", "multifaceted",
  "quietly", "steady" and "matters".

The page warns that signs only count in combination and that detectors have
"non-trivial error rates". 14. **Dense engineer prose is the mirror-image
failure.** Stacked modifiers and nouns are "hard to read and sometimes create
ambiguity". Fix them by adding prepositions and conjunctions
([MIT stacked](https://www.mit.edu/course/21/21.guide/stacked.htm)).
Nominalizations paired with "to be" are weak, so turn the noun back into the
main verb
([OER Tech Writing ch. 2](https://oer.pressbooks.pub/techwritingacrosstheprofessions/chapter/chapter-2/)). 15.
**Splitting by tier creates a drift risk, and the known answer is to
single-source facts while letting prose repeat.** Write the Docs asks for both
"ARID: Accept (some) Repetition In Documentation" and "Unique: eliminate
content overlap between separate sources". It also says "consider incorrect
documentation to be worse than missing documentation"
([WTD principles](https://www.writethedocs.org/guide/writing/docs-principles/)).
Drift is "when the same information exists in multiple places and slowly
diverges"
([MadCap](https://www.madcapsoftware.com/blog/prevent-content-drift-across-channels/),
a vendor source).

## Detailed Analysis

### 1. Two axes: audience tier × document type

Diátaxis is a strong tool for the question it asks: does this paragraph help
someone _do_ something or _understand_ something, while _studying_ or while
_working_? Its main warning is about mixing types, for example a tutorial
padded with explanation or a reference page that turns into a guide
([map](https://diataxis.fr/map/),
[start-here](https://diataxis.fr/start-here/)). It does not give a method for
adjusting a page to the reader's background. Diátaxis files that under "deep
quality" (anticipating the user, [quality](https://diataxis.fr/quality/))
without much detail. Romero's critique uses register theory from linguistics:
the same instructions are a different document for a different reader. His
proposal is to decide the audience first, before choosing a type
([Romero](https://d-romero.com/blog/what-diataxis-is-missing/)). The older
Diátaxis site had a page on "complex hierarchies" about combining audience or
product splits with the four types. That URL now returns 404 (checked
2026-11-28), so this report does not rely on its wording.

For a three-tier site, the combined picture looks like this. The tiers are
top-level sections. Inside each tier, Diátaxis types appear only where they
serve a real need:

| Tier                         | Dominant types                                                                                                         | Typical pages                                                                         |
| ---------------------------- | ---------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------- |
| A: anyone (school education) | Explanation (conceptual overview); one light "tour" that works like a tutorial                                         | What the clock shows; why the Moon has phases; what the screens mean                  |
| B: science degree            | Explanation, plus reference (equations, data sources, validation numbers)                                              | Orbital geometry; lighting/photometry model; image comparison against NASA references |
| C: developers                | How-to (build, flash, add a board), reference (Kconfig, partitions, constants), explanation (architecture, invariants) | Build guide; component map; frame pipeline; reference tables                          |

Hillel Wayne's "conceptual overview" is a page that comes _before_ the
tutorial, for people "getting ready to learn" or "evaluating whether they want
to" ([Wayne](https://www.hillelwayne.com/post/problems-with-the-4doc-model/)).
That describes tier A, and it also describes the first page of tiers B and C.

### 2. Progressive disclosure across and within tiers

NN/g gives two rules. Get the split right: what most readers need goes up
front. Make the next step obvious: the link label sets clear expectations. NN/g
also warns that more than two levels of disclosure usually hurts usability
([Nielsen](https://www.nngroup.com/articles/progressive-disclosure/)). For
docs, this suggests:

- **Across tiers:** three _parallel_ doors from the landing page, labelled by
  the reader's question ("What am I looking at?", "How is the Moon computed?",
  "How is the firmware built?"). A forced chain through A to reach C is the
  wrong shape. This is an inference from the UI research. No docs-specific
  study of three-tier navigation turned up.
- **Within a page:** lead with the short answer, as NASA Space Place does with
  "The Short Answer", and make the first paragraph's topic sentence carry the
  whole point
  ([Federal PLG](https://ies.ed.gov/rel-central/2025/01/federal-plain-language-guidelines),
  [MS scannable](https://learn.microsoft.com/en-us/style-guide/scannable-content/)).
  End with a "go deeper" link whose label names what the reader will get.
  Within a page, use one level of optional depth at most (a collapsed section
  or a link), never nested dropdowns.
- **Between pages of different tiers:** one-line pointers in place, never
  re-explanations. This follows the Diátaxis HTTPS rule: minimal explanation,
  then a link.

### 3. Sentence-level rules by tier

The plain-language rules are not just for lay readers. GOV.UK cites research
that people with higher literacy prefer plain English _more_, and the Home
Office keeps a reading age of 9 for specialist content as well
([GOV.UK](https://guidance.publishing.service.gov.uk/writing-to-gov-uk-standards/writing-guidelines/clear-language/),
[Home Office](https://design.homeoffice.gov.uk/accessibility/written-content/readability)).
What changes between tiers is the **vocabulary**, not the syntax:

- **Tier A.** Write around technical terms (Google's first jargon option). No
  acronyms. If a term is unavoidable ("waxing"), explain it in words in the
  same sentence, because hover definitions do not restore engagement (Shulman).
  Use everyday reference points and concrete images: a ball and a lamp, the
  clock's own screen.
- **Tier B.** Domain terms are allowed: elongation, phase angle, albedo,
  terminator, bidirectional reflectance. Define each at first use or link it,
  and put the equations in reference blocks. Watch for Cruz & Lombrozo's effect
  within the tier: a term like "Hapke model" can hide a step the reader cannot
  check, so state what the model assumes.
- **Tier C.** Code identifiers are allowed in code formatting (Google's rule
  for terms in code). Engineers still benefit from unpacked noun stacks.
  "Core-1 producer publishes a rows-completed watermark per strip" is fine in a
  reference table. In an explanation page it should become a sentence with a
  verb and a subject: "The renderer on core 1 records how many rows it has
  finished after each strip, and the seconds arc draws that number as a
  progress bar."

Shared rules for every tier: second person, active voice, present tense,
conditions before instructions, one idea per sentence, sentences under about 25
words, paragraphs of 5 sentences or fewer, and sentence-case headings
([Google highlights](https://developers.google.com/style/highlights),
[GOV.UK](https://guidance.publishing.service.gov.uk/writing-to-gov-uk-standards/writing-guidelines/clear-language/)).

### 4. Explaining the science

Use the evidence in this order:

1. **Start from what the reader can see.** On this project that means the clock
   face, the Moon in the sky tonight, and a lamp and ball. Then fade to the
   diagram, and then to the angle and formula (concreteness fading,
   [Fyfe 2014](https://link.springer.com/article/10.1007/s10648-014-9249-3)).
2. **Name and correct the shadow misconception explicitly in tier A.** It is
   the most common wrong model among adults
   ([LPI](https://www.lpi.usra.edu/education/workshops/unknownMoon/Wednesday/MoonPhasesEducationalResearch.pdf)),
   and it comes back over time, so a single sentence is not enough. One clear
   image (half the Moon is always lit, and we see part of the lit half) plus
   one sentence on why an eclipse is different does more.
3. **Use analogies as bridges and mark where they fail**
   ([Springer analogies](https://link.springer.com/rwe/10.1007/978-94-007-2150-0_89)).
   This conflicts with Google's ban on figurative language (see Contrarian
   Views). Resolve it by tier: analogies in A and B explanations, none in C
   reference.
4. **Against the curse of knowledge, test with real readers.** Google's
   subtraction formula (what the reader needs minus what they already have)
   makes a good review question per page, and the Newton tapping result shows
   that authors' guesses about clarity run optimistic
   ([Wikipedia](https://en.wikipedia.org/wiki/Curse_of_knowledge),
   [Google audience](https://developers.google.com/tech-writing/one/audience)).

### 5. Humanizing: two failure modes

**AI register**
([Wikipedia](https://en.wikipedia.org/wiki/Wikipedia:Signs_of_AI_writing)). The
structural signs matter more than single words:

- Puffery about significance.
- Trailing participle clauses that add fake analysis ("…, highlighting the
  importance of accuracy").
- "Serves as" in place of "is".
- "Not X, but Y" contrasts against claims nobody made.
- Triplets.
- Sections that end by summarising themselves.
- Formulaic em dashes.
- Synonym cycling. In docs this one is dangerous: if "frame", "image" and
  "render" all mean the same thing, readers will assume they are three
  different things.

Wikipedia stresses that the vocabulary drifts by model generation and that
signs count only in combination. A purge list should therefore target patterns,
plus a short list of words that are rarely needed in technical docs at all.

**Engineer register.** Noun stacks, nominalizations ("performs the computation
of"), parenthetical asides stacked inside sentences, and long chains of
qualifications ([MIT](https://www.mit.edu/course/21/21.guide/stacked.htm),
[OER](https://oer.pressbooks.pub/techwritingacrosstheprofessions/chapter/chapter-2/),
[Federal PLG](https://ies.ed.gov/rel-central/2025/01/federal-plain-language-guidelines)).
Both registers break the same rule: one idea per sentence, with an actor and a
verb.

### 6. Keeping three tiers in sync

Splitting by tier copies facts: the synodic month, the panel sizes, how often
the frame updates, what the gate measures. WTD's two principles fit together.
_Prose_ may repeat, explaining the same fact differently for each tier. _Facts_
must have one source
([WTD](https://www.writethedocs.org/guide/writing/docs-principles/)). In
Sphinx, numbers that appear in more than one tier belong in `rst_epilog`
substitutions or `.. include::` fragments. This project already single-sources
its reference tables and checks them with `check_docs_drift.py`. Extending that
gate to the numbers quoted in tiers A and B is the natural next step. Stripe's
lesson applies to tier C: examples must actually run against the current build,
because "broken code examples were the single most common failure" (vendor
teardown,
[WriteChoice](https://writechoice.io/blog/best-api-documentation-stripe-teardown)).

## Contrarian Views And Risks

- **Diátaxis is not universal.** Wayne argues that it fits _tools_ and breaks
  down for frameworks and languages, where concepts are too dense to keep
  explanation and instruction apart. Django's "explanation" section is about
  three times the size of its tutorials and how-tos combined. Wayne also argues
  the model misses conceptual overviews and examples
  ([Wayne](https://www.hillelwayne.com/post/problems-with-the-4doc-model/)). A
  hardware/science project with a dense concept map (orbital geometry,
  photometry, a rendering pipeline) is closer to his "framework" case. Expect
  explanation to dominate tiers A and B, and do not force material into four
  boxes.
- **Credit and novelty disputes.** An HN commenter says Diátaxis restates
  Django's docs approach (Jacob Kaplan-Moss, 2009). Procida replied that he
  worked on both. Another commenter points to Kolb's experiential learning
  cycle as a closer ancestor
  ([HN thread](https://news.ycombinator.com/item?id=42305899)). This does not
  change the practical advice, but it is a reason not to treat the framework as
  dogma. Diátaxis itself says "use it as a guide, not a plan".
- **Audience splitting can multiply maintenance.** Each tier is another place a
  fact can go stale, and WTD rates incorrect docs as worse than missing ones.
  If the project cannot keep three tiers current, two tiers (overview +
  technical) with optional depth may be safer.
- **More than two disclosure levels hurts usability** (NN/g). Three tiers
  presented as nested depth would violate this. Three parallel doors probably
  do not, but that is an inference.
- **Analogy vs. "no figurative language".** Google bans metaphors for a global,
  translated developer audience
  ([Google tone](https://developers.google.com/style/tone)). Science-education
  research supports well-mapped analogies. These positions serve different
  readers, which is one more argument for treating tiers differently.
- **Readability scores are a weak proxy.** The Home Office points to Word's
  reading-age checker. Critics of readability formulas have long argued that
  formulas count syllables and sentence length rather than meaning, and that
  writing to the formula can make text worse. This is Redish's ACM paper
  "Readability formulas have even more limitations than Klare discusses", which
  this pass found but could not scrape, so the point is unverified here. Use
  scores as a smoke alarm, never as a target.
- **AI-tell lists over-correct.** Humans use em dashes, triplets and "crucial".
  Wikipedia itself says signs count only in combination and links an essay
  titled "Don't be quick to assume that text is AI-generated". The 2026 list
  includes everyday words ("practical", "clearer", "steady"), so a blanket ban
  would cripple normal prose. Purge the _patterns_ and the few words that are
  almost never needed.
- **"Simple" can become condescending.** The Python devguide warns against
  talking down. Tier labels such as "Beginner" or "Easy" can repel the readers
  they are meant for. Label tiers by the question they answer.
- **Navigation may matter less with AI readers.** Tom Johnson suggests users
  may increasingly reach docs through chat assistants, which makes information
  architecture less critical for humans but still important for machine
  retrieval
  ([I'd Rather Be Writing](https://idratherbewriting.com/blog/what-is-diataxis-documentation-framework)).
  Speculative.

## Open Questions

- No study found tests a _three-tier_ split (lay / science / developer)
  directly. The evidence is assembled from UI research, learning science and
  style guides.
- How will tier A readers arrive? Probably through the GitHub README and the
  hero image. If so, the README is effectively tier A's front page, and its
  register matters more than the Sphinx landing page.
- How long should tier B be? The Cruz & Lombrozo result suggests science
  readers also over-trust jargon-heavy explanations, but the study used lay
  participants. Whether it holds for degree holders reading outside their field
  is untested.
- Does a collapsed "details" block (sphinx-design dropdown) count as
  progressive disclosure, or does it hide content from search and print? No
  docs-specific evidence turned up.
- The best way to test tier A cheaply is a hallway test with two or three
  non-technical readers, following the curse-of-knowledge literature. Formal
  usability numbers would need a study.

## Sources

| URL                                                                                                                     | Note                                                                                                 |
| ----------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------- |
| https://diataxis.fr/start-here/                                                                                         | Primary: four types, compass, map, "minimal explanation then link".                                  |
| https://diataxis.fr/compass/                                                                                            | Primary: action/cognition × acquisition/application decision table.                                  |
| https://diataxis.fr/how-to-use-diataxis/                                                                                | Primary: "guide, not a plan"; no empty scaffolds; iterate in small steps.                            |
| https://diataxis.fr/map/                                                                                                | Primary: two-dimensional structure; users enter anywhere.                                            |
| https://diataxis.fr/quality/                                                                                            | Primary: functional vs. deep quality.                                                                |
| https://diataxis.fr/explanation/                                                                                        | Primary: explanation should be bounded and talk _about_ the subject.                                 |
| https://d-romero.com/blog/what-diataxis-is-missing/                                                                     | Critique: no audience/register axis; "fork by audience before type".                                 |
| https://www.hillelwayne.com/post/problems-with-the-4doc-model/                                                          | Critique: not universal or comprehensive; conceptual overviews and examples missing.                 |
| https://news.ycombinator.com/item?id=42305899                                                                           | Discussion: origin and credit dispute; Procida's reply; Kolb ancestry.                               |
| https://idratherbewriting.com/blog/what-is-diataxis-documentation-framework                                             | Tom Johnson: compares Diátaxis to DITA and Information Mapping; AI-chat future.                      |
| https://www.nngroup.com/articles/progressive-disclosure/                                                                | Primary UX research: two levels best, information scent.                                             |
| https://link.springer.com/article/10.1007/s10648-007-9054-3                                                             | Kalyuga 2007: expertise reversal effect review.                                                      |
| https://web.mit.edu/course/21/21.guide/mixed.htm                                                                        | MIT Mayfield: strategies for mixed audiences.                                                        |
| https://medium.com/the-comprehension-engineer/how-to-write-for-two-audiences-at-once-6293633eeb51                       | Secondary (paywalled after intro): "an audience that doesn't exist".                                 |
| https://guidance.publishing.service.gov.uk/writing-to-gov-uk-standards/writing-guidelines/clear-language/               | Primary: 25-word sentences, 5-sentence paragraphs, specialists prefer plain English.                 |
| https://design.homeoffice.gov.uk/accessibility/written-content/readability                                              | Primary: reading age 9 even for specialists; acronyms.                                               |
| https://ies.ed.gov/rel-central/2025/01/federal-plain-language-guidelines                                                | Federal Plain Language Guidelines (2011 rev.): one idea per sentence, topic sentences, noun strings. |
| https://digital.gov/guides/plain-language/writing                                                                       | Primary: active voice, present tense, hidden verbs.                                                  |
| https://developers.google.com/style/highlights                                                                          | Primary: second person, active voice, conditions first.                                              |
| https://developers.google.com/style/tone                                                                                | Primary: things to avoid (simply, please note, figurative language).                                 |
| https://developers.google.com/style/jargon                                                                              | Primary: write around, replace, or define jargon.                                                    |
| https://developers.google.com/tech-writing/one/audience                                                                 | Primary: audience equation, curse of knowledge.                                                      |
| https://learn.microsoft.com/en-us/style-guide/top-10-tips-style-voice                                                   | Primary: get to the point, front-load, write like you speak.                                         |
| https://learn.microsoft.com/en-us/style-guide/scannable-content/                                                        | Primary: put first things first, patterns, navigation in long docs.                                  |
| https://devguide.python.org/documentation/style-guide/                                                                  | Primary: audience respect, economy of expression, affirmative tone.                                  |
| https://www.writethedocs.org/guide/writing/docs-principles/                                                             | Community principles: ARID vs. Unique, Cumulative, Current.                                          |
| https://news.osu.edu/the-use-of-jargon-kills-peoples-interest-in-science-politics/                                      | Press release on Shulman et al. 2020: definitions do not fix jargon.                                 |
| https://www.nature.com/articles/s41562-025-02227-0                                                                      | Cruz & Lombrozo 2025, 9 experiments: jargon inflates satisfaction, lowers comprehension.             |
| https://en.wikipedia.org/wiki/Curse_of_knowledge                                                                        | Background: Camerer et al. 1989, Newton 1990 tapping study.                                          |
| https://link.springer.com/article/10.1007/s10648-014-9249-3                                                             | Fyfe et al. 2014: concreteness fading review.                                                        |
| https://link.springer.com/rwe/10.1007/978-94-007-2150-0_89                                                              | Encyclopedia entry: analogies in science learning; TWA model references.                             |
| https://www.lpi.usra.edu/education/workshops/unknownMoon/Wednesday/MoonPhasesEducationalResearch.pdf                    | LPI: moon-phase misconception list and research summary.                                             |
| https://spark.iop.org/some-students-confuse-eclipse-ideas-phases-moon                                                   | IOP: eclipse/phase confusion with research references.                                               |
| https://www.sciencelearn.org.nz/resources/2466-the-moon-and-its-misconceptions                                          | Lay explainer: "dark side", hemisphere misconceptions.                                               |
| https://spaceplace.nasa.gov/moon-phases/en/                                                                             | Layered example: "The Short Answer" lead for young readers.                                          |
| https://science.nasa.gov/moon/moon-phases/                                                                              | Layered example: public-level captioned facts.                                                       |
| https://en.wikipedia.org/wiki/Lunar_phase                                                                               | Layered example: formula-level depth (illuminated fraction).                                         |
| https://docs.djangoproject.com/en/5.2/                                                                                  | Example: "How the documentation is organized" on the front page.                                     |
| https://docs.astropy.org/en/latest/development/docguide.html                                                            | Example: narrative docs vs. numpydoc API docs in Sphinx.                                             |
| https://writechoice.io/blog/best-api-documentation-stripe-teardown                                                      | Secondary vendor teardown: Stripe guides vs. reference, runnable examples.                           |
| https://en.wikipedia.org/wiki/Wikipedia:Signs_of_AI_writing                                                             | Primary catalogue of AI-writing signs, with caveats and era vocabulary.                              |
| https://www.mit.edu/course/21/21.guide/stacked.htm                                                                      | MIT Mayfield: stacked modifiers and nouns.                                                           |
| https://oer.pressbooks.pub/techwritingacrosstheprofessions/chapter/chapter-2/                                           | OER textbook: nominalizations and noun stacks.                                                       |
| https://www.madcapsoftware.com/blog/prevent-content-drift-across-channels/                                              | Vendor: definition of content drift, single-source governance.                                       |
| https://www.researchgate.net/publication/220517614_Readability_formulas_have_even_more_limitations_than_Klare_discusses | Found, not scraped: Redish critique of readability formulas (unverified here).                       |

## Rerun Inputs

- workflow: firecrawl-deep-research
- topic: best practices for writing technical documentation for layered
  audiences (Diátaxis + audience tiers, progressive disclosure, plain-language
  guides, science communication, humanizing prose / AI tells, contrarian views)
- depth: thorough (about 20 searches, about 40 sources)
- output: markdown

## Actionable checklist for this project

**Structure (Sphinx/furo)**

1. Make three parallel top-level toctrees, one per tier. Label each by the
   reader's question ("What am I looking at?", "How is the Moon computed?",
   "How is the firmware built?"), never by skill level ("Beginner",
   "Advanced").
2. Link all three doors from the landing page and the README. Never make tier C
   reachable only through A and B.
3. Open each tier with a conceptual overview page: what this tier covers, who
   it is for, and what the reader should already know.
4. Within a tier, add Diátaxis types only when there is content for them. No
   empty Tutorial/How-to/Reference/Explanation sections.
5. Give every page one job, either explaining, instructing or listing facts.
   Move the other kinds of content to their own page and link it.
6. Use at most one level of optional depth per page: a single dropdown or a "Go
   deeper" link. Never nest dropdowns.
7. End each tier A or B page with a "Go deeper" link that names what the reader
   will get ("the geometry behind this, with equations").
8. Link across tiers with one-line pointers. Do not re-explain the content of
   another tier.

**Every page**

9. Make the first paragraph the short answer, with the most important words
   first.
10. Let each paragraph's first sentence state its point, so a reader who skims
    only first sentences still follows the page.
11. Write one idea per sentence. Split sentences over 25 words.
12. Keep paragraphs to 5 sentences or fewer, each on one topic.
13. Use "you", active voice and present tense. Put conditions before
    instructions ("To flash the knob, run…").
14. Use sentence case for headings, with the keyword first.
15. Use one term for one thing across all tiers. Do not alternate between
    "frame", "image" and "render" for the same object.
16. Delete "simply", "just", "easy", "please note", "it's worth noting" and
    "let's", along with exclamation marks.

**Tier A (school education)**

17. Write around technical terms instead of defining them. Do not rely on
    glossary tooltips, because defined jargon still puts readers off.
18. Use no acronyms (ESP32, LVGL, AMOLED, DEM) in body text. Name the thing in
    words ("the small computer inside the clock").
19. Start from what readers can see: the clock face, tonight's Moon, a lamp and
    a ball. Then show one diagram. No formulas.
20. State and correct the Earth's-shadow misconception explicitly, with a
    picture that shows half the Moon is always lit. Explain in one sentence how
    an eclipse differs.
21. If you use an analogy, say in one sentence where it stops being true.
22. Before publishing, have one non-technical person read the page and say back
    what it means.

**Tier B (science degree)**

23. Define domain terms (elongation, phase angle, albedo, terminator, BRDF) at
    first use or link a trusted definition.
24. Go from concrete to abstract on each page: a rendered example first, then
    the geometry, then the equation.
25. Put equations, constants and data provenance (NASA SVS kits, gate
    thresholds) in reference blocks, separate from the explanation prose.
26. State the assumptions behind every named model or metric, so the name does
    not hide a missing step.
27. Show the image-comparison results with figures and real numbers from the
    gate, and say what an acceptable result means.

**Tier C (developers)**

28. Put identifiers, Kconfig symbols and file paths in code formatting. Use
    them only to refer to the code item itself.
29. Unpack noun stacks longer than three words in explanation pages
    ("rows-completed watermark per strip" becomes "after each strip, the
    renderer records how many rows are done"). Keep the dense form only in
    reference tables.
30. Move nested parenthetical asides into their own sentences or footnotes.
31. Make every command and example in how-to pages copy-paste runnable against
    the current tree. Re-run them when the build steps change.
32. Keep reference pages shaped like the code: one page per component or
    Kconfig menu, generated from source where possible.

**Keeping tiers in sync**

33. Single-source any number quoted in more than one tier (synodic month, panel
    sizes, refresh cadence, flash budget) via `rst_epilog` substitutions or
    `.. include::` fragments.
34. Extend `check_docs_drift.py` to cover numbers quoted in tiers A and B, not
    only the reference tables.
35. When a fact changes, search all three tiers for it, then fix or delete the
    stale copies. A wrong page is worse than a missing one.

**Purge list: AI-tell words and patterns** (flag them in review or a linter
such as Vale with custom rules; a single hit is not proof)

36. Words: delve, tapestry, testament, pivotal, crucial, vital, underscore(s),
    highlight(ing) (figurative), showcase/showcasing, boast(s) (for "has"),
    foster(ing), leverage, multifaceted, robust, seamless(ly),
    intricate/intricacies, interplay, landscape (figurative), realm,
    meticulous(ly), vibrant, enduring, garner, align with, resonate, elevate,
    empower, unlock, harness, navigate (figurative), journey, quietly, "a key
    role".
37. Phrases: "serves as", "stands as", "functions as" (use "is"); "it's worth
    noting", "it's important to note"; "plays a crucial role"; "in today's …";
    "at its core"; "when it comes to"; "In summary", "In conclusion", "Overall"
    as paragraph openers; "I hope this helps"; "Let's dive in".
38. Structures: "not just X, but Y" and "not X, but Y" against claims nobody
    made; reflexive triplets ("fast, reliable, and elegant"); trailing "…,
    ensuring/highlighting/reflecting …" clauses that add fake analysis; a
    summary sentence that repeats the section.
39. Punctuation and rhythm: em dashes used for punch (prefer a full stop, a
    colon or a comma); every sentence the same length; synonym cycling to avoid
    repeating a word.
40. Mirror-image engineer tells: noun stacks longer than three words,
    "-tion/-ment + is/are" sentences ("performs the computation of" becomes
    "computes"), stacked parenthetical asides, undefined acronyms, and "(see X;
    cf. Y; the Z leg…)" chains inside one sentence.
