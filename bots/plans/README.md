# A plan for a map

The bots work out by themselves what a map asks for and how to get there. A file here tells them what is special about
one map: `oasis.plan` is for `oasis`. A map without a file needs none. Each file becomes part of the game when it is
built. A server can try its own: `bots/<map>.plan` in its game folder comes before the one that is built in.

Everything here is our own work: the places come from the maps themselves and from our own matches. Other bots may give
ideas, but no code, files or positions.

    # a remark
    side allies                       what follows is for this side (axis or allies)
    undo mortar                       does without something all maps have, for the whole match. mortar: an attacker brings
                                      one after five minutes and fires from far behind. one-target: the attack keeps to the
                                      target with the shortest way of the last half minute
    strategy "from the south"         a side follows one at a time, and picks the first by chance
        chance 2                      twice as likely as one without this line
        from 300                      not before so many seconds into the match
        lasts 400                     seconds, then another one
        fails 3                       or after so many failed assaults
        stands "the Bridge"           only while this stands, so that it can be blown up; up to three such lines
        gone "cavedoor_solid"         only while it does not. Besides a target's name this may be the scriptname of
                                      anything on the map, for what is no target: doors that a tank shoots open
        share 0.75                    of the bots that go for the main effort; the others hold
        aim "the Old City Wall" 1.5   how much a target counts, against what the bots think themselves; 0 is never
        class medic 3                 at least so many (soldier, medic, engineer, fieldops, covert)
        weapon soldier mortar         smg, rifle, scope, panzer, gun, flame or mortar
        gather 7316 3196 -474 250 3   attackers wait here (feet, how wide) until three are there, 15 seconds at most
        avoid all 6600 6000 -540 700 4000       a place (feet), how wide, and how much longer the way through it seems;
                                                all, or only the first or the second of a side's two groups
        shell -3900 -5400 220         shells, planes and the mortar come down here while nobody better is seen; up to six
        smoke -4000 -5100 220         a covert ops throws smoke here while comrades are near; up to six
        man -3616 -1984 990           always somebody behind the machine gun that stands here; up to three
        post soldier 1 2 3 4 5 6 300  a place to hold (feet), where to look from there, and how much that matters;
                                      for a class, for a fighter (all but engineers) or for any

`bots_report 1` tells which strategy a side tries, and the names of the targets ("bots: aim ...").
