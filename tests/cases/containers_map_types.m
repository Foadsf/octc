% containers.Map: key and value types, conversions, messages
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
c = {
  {int8([1 2]), {1, 2}}
  {true, 1}
  {{int8(1), 2}, {1, 2}}
  {{int8(1), int8(2)}, {1, 2}}
  {{single(1), 2}, {1, 2}}
  {{int8(1), int16(2)}, {1, 2}}
  {{true, false}, {1, 2}}
  {{single(1), single(2)}, {1, 2}}
  {{int32(1), int32(2)}, {1, 2}}
  {{int32(1), 2}, {1, 2}}
  {{int64(1), uint64(2)}, {1, 2}}
  {int32(5), 1}
  {uint8(5), 1}
  {["ab";"cd"], 1}
  {{["ab";"cd"], "x"}, {1, 2}}
  {[-1 3 -5 0 NaN Inf -Inf], num2cell(1:7)}
  {"a", 1i}
  {{"a", "b"}, {1i, 2i}}
  {{"a", "b"}, [1i 2]}
  {"a", {{1}}}
  {"a", {1}, "UniformValues", 5}
  {"a", {1}, "UniformValues", "x"}
  {{"a", "b"}, {"x", "y"}, "UniformValues", true}
  {{"a", "b"}, {[1 2], 3}, "UniformValues", true}
  {{"a", "b"}, {1, true}, "UniformValues", true}
  {{"a", "b"}, {1, single(2)}, "UniformValues", true}
  {"a", [1 2], "UniformValues", true}
  {{"a", "b"}, {{1}, {2}}, "UniformValues", true}
  {{"a", "b"}, "xy"}
  {{"a", "b"}, [true false]}
  {"a", ""}
  {{"a", "b"}, {"", "x"}}
  {"a", true}
  {"a", @sin}
  {"a", struct("x", 1)}
  {[1 2], "ab"}
  {[1 2]}
  {5}
  {{"a"}}
  {"KeyType", "char", "ValueType", 5}
  {"ValueType", "any", "foo", 5}
  {"KeyType", "char", "foo", "any"}
  {"KeyType", "char", "KeyType", "double"}
  {"UniformValues", true, "KeyType", "double"}
  {[1.5 1.5000001], [1 2]}
  {{1, "a"}, 5}
  {{}, []}
  {{}, 1}
  {{""}, {1}}
  {{zeros(1,0), "a"}, {1, 2}}
  {{"a", {1}}, {1, 2}}
  {{"a", [1 2]}, {1, 2}}
  {"a", 1, "UniformValues", true, 5}
  {1, 2, "UniformValues"}
  {{'a', 'b', 'c'}', [1 2 3]}
  {{"a", "b"}, {int8(1), 2}}
  {{"a", "b"}, [1;2]}
  {{"a", "b"; "c", "d"}, [1 2;3 4]}
  {"KeyType", "double", "UniformValues", false}
  {"UniformValues", false, "ValueType", "any"}
  {"KeyType", "CHAR", "ValueType", "ANY"}
  {ones(0,3), {}}
  {"KEYTYPE", "char", "VALUETYPE", "any"}
  {{"a","b"}, sparse([1 2])}
};
for k = 1:numel (c) try, q = containers.Map (c{k}{:}); printf ("%d: %s %s %d\n", k, q.KeyType, q.ValueType, q.Count); pr ("  k", q.keys ()); pr ("  v", q.values ()); catch e, printf ("%d error <%s>: %s\n", k, e.identifier, e.message); end; end
a = containers.Map ({"a", "b"}, [1 2]);
b = containers.Map ({"b", "c"}, [20 30]);
lastwarn ("");
h = [a, b];
disp (lastwarn ());
pr ("h", h.keys ());
n = containers.Map ("KeyType", "double", "ValueType", "any");
n2 = containers.Map (1, "x");
v = [n; n2];
disp (v.ValueType);
disp (v.KeyType);
show ("vcm", 1, @() [a; containers.Map("z", "str")].ValueType);
show ("vcm2", 1, @() vertcat (a, n));
show ("e1", 1, @() n(1e10));
show ("e2", 1, @() n(123456));
show ("e3", 1, @() n(1e-5));
show ("e4", 1, @() n(-2.25));
show ("e6", 1, @() n.values ({1.5}));
show ("e7", 1, @() n(single (0.1)));
show ("e9", 1, @() n(int8 (4)));
show ("e11", 1, @() n.isKey ([1 2;3 4]));
show ("e12", 1, @() n.isKey ({}));
show ("e13", 1, @() n.isKey ([]));
show ("e14", 1, @() a.isKey (""));
show ("e15", 1, @() a.isKey (["a";"b"]));
show ("e16", 1, @() n(12345.678));
show ("e17", 1, @() n(Inf));
show ("e18", 1, @() n(true));
show ("e21", 1, @() a(["a";"b"]));
show ("e22", 1, @() a.values ({}));
i32 = containers.Map ("KeyType", "int32", "ValueType", "any");
i32(5) = 1;
show ("i1", 1, @() i32(7.4));
show ("i2", 1, @() i32.isKey (5.2));
show ("i3", 1, @() i32.isKey ({5.2, 5}));
show ("i4", 1, @() i32.values ({5.2}));
show ("i5", 1, @() i32.remove (5.2).Count);
show ("i6", 1, @() i32(NaN));
i32(1e12) = 2;
pr ("i7", i32.keys ());
show ("i8", 1, @() i32.isKey ([5 6]));
d = containers.Map ("KeyType", "char", "ValueType", "double");
try, d("a") = 1i; pr ("d", d("a")); catch e, disp (e.message); end
try, d("b") = []; pr ("d", d("b")); catch e, disp (e.message); end
try, d("c") = {1}; catch e, disp (e.message); end
try, d("d") = int8 (3); pr ("d", d("d")); catch e, disp (e.message); end
try, d("e") = "x"; catch e, disp (e.message); end
g = containers.Map ("KeyType", "char", "ValueType", "int8");
g("a") = 300;
pr ("g", g("a"));
g("a") = 1.6;
pr ("g", g("a"));
l = containers.Map ("KeyType", "char", "ValueType", "logical");
try, l("a") = NaN; catch e, disp (e.message); end
s = containers.Map ("KeyType", "char", "ValueType", "char");
try, s("a") = ["ab";"cd"]; pr ("s", s("a")); catch e, disp (e.message); end
try, s("b") = ""; pr ("s", s("b")); catch e, disp (e.message); end
r = containers.Map ({"a", "b", "c"}, 1:3);
r.remove ({"a"; "c"});
pr ("r", r.keys ());
r.remove ({});
disp (r.Count);
show ("r1", 1, @() r.remove (["b";"c"]).Count);
show ("r2", 1, @() r.remove ({1, "b"}).Count);
n(1) = 1;
n(2) = 2;
n(3) = 3;
n.remove ([1 2]);
disp (n.Count);
n.remove ({3, 4});
disp (n.Count);
n.keys
try, m = containers.Map (); m(1, 2) = 3; catch e, disp (e.message); end
try, m = containers.Map (); x = m.Count (); disp (x); m.keys{1}, catch e, disp (e.message); end
try, x = containers.Map; disp (class (x)); x.KeyType, catch e, disp (e.message); end
try, x = containers.Map ("a", 1)("a"), catch e, disp (e.message); end
try, containers.Map ("a", 1), catch e, disp (e.message); end
try, containers.Map ("a", 1).keys (), catch e, disp (e.message); end
try, x = containers.Map ("a", 1).foo, catch e, disp (e.message); end
n = containers.Map ("KeyType", "double", "ValueType", "any"), z.q.m = n;
z
w = {1, n}
try, m = containers.Map (); m.x.y = 1; catch e, disp (e.message); end
try, m = containers.Map (); [m("a"), m("b")] = deal (1, 2); disp (m.Count); catch e, disp (e.message); end
try, m = containers.Map (); m("a") += 1; catch e, disp (e.message); end
try, m = containers.Map ("a", 1); m("a") += 1; disp (m("a")); catch e, disp (e.message); end
try, m = containers.Map ("a", 1); m("a") = m("a") + 1; m("a") *= 5; disp (m("a")); catch e, disp (e.message); end
try, m = containers.Map ("a", 1); [m.keys(); m.values()], catch e, disp (e.message); end
try, m = containers.Map ("a", {{1,2}}); m("a"){2}, catch e, disp (e.message); end
try, m = containers.Map ("a", struct ("x", 5)); m("a").x, catch e, disp (e.message); end
try, m = containers.Map ("a", @(x) x + 1); m("a")(4), catch e, disp (e.message); end
