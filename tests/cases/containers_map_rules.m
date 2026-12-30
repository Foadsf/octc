% containers.Map: assignment, handles, concatenation, use in expressions, messages
1;
function show (label, n, f, varargin)
  o = cell (1, n);
  try
    [o{:}] = f (varargin{:});
    for k = 1:n
      pr (sprintf ("%s <%d>", label, k), o{k});
    end
  catch e
    printf ("%s error <%s>: %s\n", label, e.identifier, first_line (e.message));
  end
end
function s = first_line (s)
  s = regexprep (s, '(\.  Correct usage is:)?\n.*$', '');
end
function pr (label, x)
  if (iscell (x))
    printf ("%s cell [%s]\n", label, num2str (size (x)));
    for k = 1:numel (x)
      pr (sprintf ("%s{%d}", label, k), x{k});
    end
  elseif (ischar (x))
    printf ("%s char, double-quoted %d [%s]:", label, is_dq_string (x), num2str (size (x)));
    printf (" %d", double (x));
    if (all (double (x(:)) < 128))
      printf (" |%s|", strrep (x, "\0", "<nul>"));
    end
    printf ("\n");
  elseif (isnumeric (x) || islogical (x))
    printf ("%s %s [%s]:", label, class (x), num2str (size (x)));
    printf (" %.10g", x);
    printf ("\n");
  else
    printf ("%s ", label);
    disp (class (x));
  end
end
m = containers.Map ();
try, m(1) = 2; catch e, disp (e.message); disp (e.identifier); end
try, m("a").x = 2; catch e, disp (e.message); end
try, m("a") = struct ("x", 1); m("a").x = 5; disp (m("a")); catch e, disp (e.message); end
try, disp (m("a").x); catch e, disp (e.message); end
try, m("v") = [1 2 3]; m("v")(2) = 7; disp (m("v")); catch e, disp (e.message); end
try, m{"a"} = 1; catch e, disp (e.message); end
try, m.Count = 5; catch e, disp (e.message); end
try, m.KeyType = "double"; catch e, disp (e.message); end
try, m.foo = 5; catch e, disp (e.message); end
try, m.foo, catch e, disp (e.message); end
try, m.foo (3), catch e, disp (e.message); end
try, m("a", "b") = 5; catch e, disp (e.message); end
try, m({"a"}) = 5; catch e, disp (e.message); end
try, m([]) = 5; catch e, disp (e.message); end
try, m(:) = 5; catch e, disp (e.message); end
try, m("a") = []; disp (m.Count); pr ("a", m("a")); catch e, disp (e.message); end
try, m("v") += 1; disp (m("v")); catch e, disp (e.message); end
try, m(["ab";"cd"]) = 1; catch e, disp (e.message); end
try, m("") = 1; pr ("k", m.keys ()); catch e, disp (e.message); end
try, x = m(""); disp (x); catch e, disp (e.message); end
a = containers.Map ({"a", "b"}, [1 2]);
b = containers.Map ({"b", "c"}, [20 30]);
c = [a; b];
pr ("vc k", c.keys ());
pr ("vc v", c.values ());
disp (a.Count);
try, d = [a, b]; catch e, disp (e.message); end
disp (isobject (a));
disp (isa (a, "handle"));
disp (isa (a, "containers.Map"));
disp (is_function_handle (a));
disp (isstruct (a));
disp (iscell (a));
disp (isnumeric (a));
disp (a.isKey ("a"));
disp (a.keys (){2});
disp (a.values (){1});
disp (a.length ());
show ("dotn", 1, @() a.numel ());
show ("dote", 1, @() a.isempty ());
show ("dots", 1, @() a.size ());
show ("dotndims", 1, @() a.ndims ());
show ("cntarg", 1, @() a.Count (1));
show ("keysidx", 1, @() a.keys (){1}(1));
show ("hc", 1, @() [a, b]);
show ("hc3", 1, @() [a; b; b].keys ());
show ("cat1", 1, @() cat (1, a, b));
show ("vcc", 1, @() vertcat (a, b).keys ());
show ("vc1", 1, @() [a].keys ());
disp (a.Count + 1);
try, disp (a == a); catch e, disp (e.message); end
try, disp (isequal (a, a)); catch e, disp (e.message); end
try, disp (isequal (a, b)); catch e, disp (e.message); end
f = a;
f("z") = 9;
disp (a("z"));
function chg (q), q("fn") = 1; end
chg (a);
disp (a.isKey ("fn"));
for k = keys (a) printf ("%s=%d\n", k{1}, a(k{1})); end
s.m = a;
disp (s.m("a"));
s.m("a") = 11;
disp (a("a"));
cc = {a};
disp (cc{1}("a"));
cc{1}("a") = 12;
disp (a("a"));
s
cc
disp (s.m.Count);
disp (s.m.keys (){1});
u = containers.Map ("UniformValues", false);
try, u("k") = {1, 2}; catch e, disp (e.message); end
u("k") = 5;
disp (u.ValueType);
v = containers.Map ({"a", "b"}, {1, 2});
disp (v.ValueType);
try, v("c") = "x"; catch e, disp (e.message); end
v = containers.Map ("KeyType", "int32", "ValueType", "double");
v(1.6) = 3;
pr ("vk", v.keys ());
v(3) = 4;
disp (v(3));
try, v(1), catch e, disp (e.message); end
cellfun (@(k) printf ("<%s>", k), a.keys ());
printf ("\n");
pr ("cf", cellfun (@(k) a(k), a.keys ()));
try, a(1), catch e, disp (e.identifier); disp (e.message); end
try, a("q"), catch e, disp (e.identifier); disp (e.message); end
try, a.remove ("q"), catch e, disp (e.identifier); disp (e.message); end
try, a.values ({"q"}), catch e, disp (e.identifier); disp (e.message); end
try, a.values ({"q", "r"}), catch e, disp (e.identifier); disp (e.message); end
try, keys (a, 1), catch e, disp (e.message); end
try, values (a, 1, 2), catch e, disp (e.message); end
try, remove (a, 1, 2), catch e, disp (e.message); end
try, numel (a, 1), catch e, disp (e.message); end
try, disp (size (a, 1)); catch e, disp (e.message); end
try, disp (a(end)); catch e, disp (e.message); end
pr ("p", properties (a));
disp (ismethod (a, "keys"));
disp (isprop (a, "Count"));
try, pr ("fn", fieldnames (a)); catch e, disp (e.message); end
g = @containers.Map;
h = g ();
disp (class (h));
h = feval ("containers.Map", "a", 4);
disp (h("a"));
z = containers.Map ("KeyType", "double", "ValueType", "any");
for k = 5:-1:1 z(k) = k^2; end
pr ("z", cell2mat (z.values ()));
pr ("zk", cell2mat (z.keys ()));
z(3) = -1;
disp (z(3));
disp (z.Count);
w = containers.Map ({"one", "two"}, {containers.Map("a", 1), containers.Map("b", 2)});
disp (w("one")("a"));
disp (w("two").keys ());
try, w("one")("a") = 77; catch e, disp (e.message); end
disp (w("one")("a"));
t = a;
clear a;
disp (t.Count);
isempty (t), numel (t), t.keys
y = {containers.Map()};
y
x = containers.Map (single (1.5), 3);
pr ("x", x.keys ());
x = containers.Map (int8 (5), 3);
pr ("x", x.keys ());
disp (x.KeyType);
k = containers.Map ({"x1", "x10", "x2", "X", "_", "1"}, 1:6);
pr ("k", k.keys ());
pr ("v", k.values ());
ee = containers.Map ("KeyType", "char", "ValueType", "any");
ee
ee("q") = 1;
for i = 1:3 ee(sprintf ("%d", i)) = i; end
pr ("e", ee.values ({"1", "3"}));
