#!/usr/bin/env python3
"""Word lists for the game Word (src/apps/games_word.h): writes src/apps/games_word_data.h.

Guesses: every five-letter, all-lowercase a-z word of /usr/share/dict/words (macOS: Webster's Second
International, 1934, in the public domain), together with the answers below.
Answers: the list in this file. It was written by hand for this game, theme by theme: common, everyday,
inoffensive words; no proper nouns, no obscure words, and no plurals made by just adding s. Edit it freely:
one word or many on a line, '#' starts a comment. Run this script again afterwards.

In the header the guesses are sorted and stored five bytes each in one array (binary-searched by the game),
and the answers are indexes into it, shuffled by a fixed seed so neighbours are unrelated. The game picks a
day's answer with games::Rng(games::daySeed(yyyymmdd, WORD_SALT)); the salt is chosen here (see find_salt).

Usage: python3 tools/word_lists.py [-check]      (-check: report on the lists, write nothing)
"""
import os
import sys

DICT = "/usr/share/dict/words"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "apps", "games_word_data.h")
SHUFFLE_SEED = 0x50455243   # "PERC": fixed, so the header is the same every time it is made
DESIGN_DAY, DESIGN_WORD = 20261117, "perch"   # the day and the answer the design boards show

ANSWERS = """
# food and the kitchen
apple lemon mango melon grape peach berry olive onion salad pasta pizza bacon steak gravy sauce spice curry
candy cocoa mocha latte water juice fruit bread toast flour sugar honey cream dairy yeast dough crust crumb
slice roast grill steam whisk ladle stove mixer timer grate blend chill serve taste tasty salty sweet spicy
crisp juicy fresh stale lunch feast snack drink broth pecan maize wheat grain syrup icing fudge jelly bagel
donut wafer cider gourd basil thyme minty tangy zesty diner plate spoon knife apron towel kebab sushi
# the outdoors and the weather
river ocean beach coast shore cliff creek brook marsh swamp field grass plant bloom petal daisy tulip lilac
poppy maple birch cedar acorn thorn trunk leafy grove ridge slope stone rocky sandy muddy earth world globe
cloud storm rainy sunny windy foggy misty frost snowy sleet flood tidal light shade night orbit comet lunar
solar glade canal delta gully shrub mossy humid balmy clear stony
# animals
horse sheep camel zebra tiger otter moose mouse bunny puppy kitty hound whale shark trout squid snail crane
eagle raven robin finch goose heron stork quail perch koala panda llama lemur hippo rhino gecko snake bison
hyena sloth skunk tabby chick flock swarm fuzzy furry snout
# the body and what it does
heart brain elbow wrist thumb ankle chest spine skull cheek tooth mouth waist nerve sight smell touch voice
laugh smile sleep dream blink shrug snore
# clothes
shirt skirt dress scarf glove cloak tunic denim linen satin badge pouch purse watch
# the house and things in it
house cabin lodge hotel villa tower attic porch patio fence brick floor stair ledge lobby couch table chair
stool bench shelf clock frame quilt sheet broom brush paint screw drill cable torch match flame smoke ember
spark blaze hinge latch lever valve wheel chain strap crate plank cloth label stack bunch batch vault
# getting about
train track truck wagon coach ferry canoe kayak yacht cargo brake motor pedal route trail alley plaza depot
pilot drive cycle climb float drift glide visit guest atlas
# music, pictures and words
music piano flute cello banjo organ tempo chord lyric opera choir dance waltz tango sound noise quiet radio
video movie photo image craft model story novel verse prose comic paper print write diary title index essay
quote fable
# school and thinking
class grade learn teach study tutor chalk ruler score count digit equal ratio angle graph chart curve prism
laser logic proof truth think guess solve
# work, money and people
money price cheap value worth trade store stall buyer owner offer order stock share spend bonus check total
extra spare skill build maker baker miner nurse judge clerk agent guard guide actor diver rider racer mason
usher child adult human youth elder uncle niece bride groom buddy crowd chief mayor queen scout
# things people do
begin start pause close enter leave reach carry bring fetch throw catch raise lower crawl march stand kneel
twist shake slide spill empty clean sweep scrub rinse press patch break crack smash split carve shape erase
trace speak shout argue agree greet thank bless trust doubt admit allow avoid blame cheer chase claim cover
dodge enjoy exist focus grant hurry merge mount point prove relax reply reset sense shine stare stick
tease treat unite waste weigh worry yield adapt adopt alert alter amuse apply awake bathe boast boost
cling delay elect equip flash gleam grasp groan growl hover knock knead marry nudge pluck refer renew scoop
skate steer swing swirl thump twirl
# what things are like
happy merry jolly proud brave eager quick rapid swift silly funny witty smart sharp blunt rough solid heavy
giant large small short broad thick tight loose dirty messy shiny plain fancy vivid black white green brown
amber ivory young early first final third fifth eight seven three forty fifty sixty dozen royal noble loyal
local rural urban civic legal moral ideal usual exact basic major minor upper inner outer north south front
right above below under among about after again ahead alone along apart aside since until while where
there often never maybe quite today
# ideas, games and the rest
peace grace pride faith glory unity power force speed space place piece group party event level layer stage
phase limit range scope scale style theme topic issue cause basis habit hobby sport prize medal award squad
rival relay rally pitch court arena chess joker token board block teddy phone pixel audio email swipe click
input panel alarm sonic angel fairy magic charm ghost crown jewel pearl metal steel brass glass month daily
"""


def xorshift(seed):   # the same generator as games::Rng, so the shuffle does not depend on Python's random
    s = seed or 0x9E3779B9
    while True:
        s ^= (s << 13) & 0xFFFFFFFF; s ^= s >> 17; s ^= (s << 5) & 0xFFFFFFFF
        yield s


def day_seed(day, salt):   # games::daySeed
    return ((day * 2654435761) & 0xFFFFFFFF) ^ salt


def pick(day, salt, n):   # the game's choice for a day: the first number of the day's generator
    return next(xorshift(day_seed(day, salt))) % n


def find_salt(shuffled):
    """The salt is "WORD" in ASCII with its low bits counted up until the day on the design boards
    (Tuesday 17 November 2026) reads PERCH, so the device and the boards can be compared side by side."""
    base = 0x574F5244
    if DESIGN_WORD not in shuffled: return base
    for k in range(1 << 20):
        if shuffled[pick(DESIGN_DAY, base + k, len(shuffled))] == DESIGN_WORD: return base + k
    return base


def main():
    check = "-check" in sys.argv
    answers, seen = [], set()
    for line in ANSWERS.splitlines():
        for w in line.split("#")[0].split():
            if len(w) != 5 or not all("a" <= c <= "z" for c in w): sys.exit("not five letters a-z: " + w)
            if w in seen: sys.exit("twice in the answers: " + w)
            seen.add(w); answers.append(w)
    if len(answers) < 600: sys.exit("only %d answers" % len(answers))
    with open(DICT) as f: web = {w for w in (l.strip() for l in f) if len(w) == 5 and all("a" <= c <= "z" for c in w)}
    guesses = sorted(web | seen)
    if len(guesses) > 65535: sys.exit("too many guesses for 16-bit indexes")
    odd = sorted(w for w in answers if w not in web)
    plural = sorted(w for w in answers if w.endswith("s") and not w.endswith("ss") and w[:-1] in {l.strip() for l in open(DICT)})
    print("%d answers, %d guesses" % (len(answers), len(guesses)))
    print("answers not in the dictionary (check the spelling):", " ".join(odd) or "none")
    print("answers that may be plurals:", " ".join(plural) or "none")

    shuffled = sorted(answers); rng = xorshift(SHUFFLE_SEED)
    for i in range(len(shuffled) - 1, 0, -1):
        j = next(rng) % (i + 1); shuffled[i], shuffled[j] = shuffled[j], shuffled[i]
    salt = find_salt(shuffled)
    print("salt 0x%08X: %d is %s" % (salt, DESIGN_DAY, shuffled[pick(DESIGN_DAY, salt, len(shuffled))]))
    if check: return

    at = {w: i for i, w in enumerate(guesses)}
    o = ["#pragma once",
         "// Word lists for the game Word. Made by tools/word_lists.py: do not edit, edit the script and run it again.",
         "// Guesses: the five-letter words of Webster's Second International (public domain) and our answers, sorted,",
         "// five bytes each with nothing between them. Answers: our own list, as indexes into the guesses, shuffled.",
         "#include <stdint.h>", "", "namespace games_word {", "",
         "static constexpr int WORD_GUESSES = %d, WORD_ANSWERS = %d;" % (len(guesses), len(answers)),
         "// The salt of games::daySeed for a day's answer: \"WORD\" in ASCII (0x574F5244), counted up until the day on the",
         "// design boards, 17 November 2026, reads PERCH.",
         "static constexpr uint32_t WORD_SALT = 0x%08Xu;" % salt, "",
         "static const char WORD_GUESS[WORD_GUESSES * 5 + 1] ="]
    for i in range(0, len(guesses), 20): o.append('  "' + "".join(guesses[i:i + 20]) + '"')
    o[-1] += ";"
    o += ["", "static const uint16_t WORD_ANSWER[WORD_ANSWERS] = {"]
    for i in range(0, len(shuffled), 20): o.append("  " + ",".join(str(at[w]) for w in shuffled[i:i + 20]) + ",")
    o += ["};", "", "}  // namespace games_word", ""]
    with open(OUT, "w") as f: f.write("\n".join(o))
    print("wrote", os.path.normpath(OUT))


main()
