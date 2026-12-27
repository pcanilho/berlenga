# patch.py PROGRAM VARIANT: changes the cluster compaction shader's text inside the program (same length, blanks fill the rest).
import sys
path, variant = sys.argv[1:]
d = open(path, "rb").read()

def swap(old, new, count=None):
    global d
    old, new = old.encode(), new.encode()
    assert old in d, old
    assert len(new) <= len(old), len(new) - len(old)
    print(variant, d.count(old), "places")
    d = d.replace(old, new + b" " * (len(old) - len(new)))

ALLOCATE = """			commands.data[i].whole[1] = 1u;
			continue;
		}
		state.jobs[i].base = state.used;
		commands.data[i].draw[0] = n;
		commands.data[i].draw[1] = 1u;
		commands.data[i].draw[2] = state.used;
		state.used += n;
"""
COPY = "	bool drawn = k < state.jobs[params.job].clusters;\n	Visible v = visible_clusters.data[params.visible_offset + (drawn ? k : 0u)];\n"
if variant == "no_draws":
    swap(ALLOCATE, ALLOCATE.replace("draw[1] = 1u", "draw[1] = 0u"))
elif variant == "copy_nothing":
    swap(COPY, "	bool drawn = false;\n	Visible v = Visible(0u, 0u);\n")
elif variant == "no_copies":
    swap("COPY_GROUPS_X - 1u) / COPY_GROUPS_X;\n", "COPY_GROUPS_X - 1u) * 0u;\n")
elif variant == "never_zero":
    # A copy of nothing dispatches one workgroup that does nothing, not none.
    a = "	for (uint i = params.job; i < params.job_end; i++) {\n		uint n = state.jobs[i].indices;\n		state.needed += n;\n		if (n == 0u) {\n			continue; \n		}\n"
    b = " for (uint i = params.job; i < params.job_end; i++) {\nuint n = state.jobs[i].indices; state.needed += n;\ncommands.data[i].dispatch[0] = 1u;\nif (n == 0u) continue;\n"
    if len(b) > len(a):
        # room from the next block's tabs
        a += "		if (n > params.capacity - state.used) {\n" + ALLOCATE
        b += "if (n > params.capacity - state.used) {\n" + ALLOCATE.replace("\t", "")
    swap(a, b)
    swap(COPY, " bool drawn = k<state.jobs[params.job].clusters;\nVisible v=drawn?visible_clusters.data[params.visible_offset+k]:Visible(0u,0u);\n")
elif variant != "as_is":
    sys.exit("unknown")
open(path, "wb").write(d)
