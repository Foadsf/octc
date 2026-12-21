// lists, typed lists, structures, cells and overloading
mode(0)
l = list(1, "a", [1 2 3])
l($+1) = %t;
size(l)
l(2)
l(3)(2)
l(2) = null()
[x, y] = l(1:2)
l2 = lstcat(l, list("end"))
nested = list(1, list(2, list(3)))
nested(2)(2)(1)
nested(2)(1) = 20
s.a = 1;
s.b = "text";
s.c.d = [1 2 3];
s
s.c.d(2)
s.c.d($+1) = 4;
s.c
isfield(s, "b")
isfield(s, ["a" "zz"])
fieldnames(s)
t(3).v = 5;
size(t)
t(3)
t(1).v
people = struct("name", {"Ann", "Bob"});
people(2).name
c = cell(2, 2)
c{1, 1} = "x";
c{2, 2} = 1:3;
c
c{2, 2}(3)
size(c)
function r = point(x, y), r = tlist(["point", "x", "y"], x, y); endfunction
function r = %point_a_point(a, b), r = point(a.x + b.x, a.y + b.y); endfunction
function r = %point_s(a), r = point(-a.x, -a.y); endfunction
function %point_p(a), mprintf("(%g, %g)\n", a.x, a.y); endfunction
function r = %point_eq(a, b), r = a.x == b.x & a.y == b.y; endfunction
function r = %s_m_point(k, a), r = point(k * a.x, k * a.y); endfunction
p = point(1, 2)
q = p + point(10, 20)
-p
3 * p
p.x = 7;
p.x
p(1)
typeof(p)
typeof(l), typeof(s), typeof(c)
type(p), type(l)
