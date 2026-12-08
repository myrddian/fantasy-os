// The second file of top_level.HC. MakeP(a) returns {a, a + 1}.
I32 Step(I32 d);

class P {
    I32 a;
    I32 b;
};

class P MakeP(I32 a)
{
    class P p;

    p.a = a;
    p.b = a + 1;
    return p;
}

class P gp;

Step(4);
"second\n";
Step(MakeP(5).b - 1);
gp = MakeP(2);
Step(gp.a + gp.b + 1);

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
