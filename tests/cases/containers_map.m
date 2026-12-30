% containers.Map: constructor, chained calls, indexing, keys, values, display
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
show ("chain keys", 1, @() containers.Map ("a", 1).keys ());
show ("chain keys2", 1, @() containers.Map ({"b", "a"}, [1 2]).keys ());
show ("chain values", 1, @() containers.Map ({"b", "a"}, [1 2]).values ());
show ("chain Count", 1, @() containers.Map ({"b", "a"}, [1 2]).Count);
show ("chain isKey", 1, @() containers.Map ({"b", "a"}, [1 2]).isKey ("a"));
show ("chain values{}", 1, @() containers.Map ({"b", "a"}, [1 2]).values ({"a"}));
show ("chain nopar", 1, @() containers.Map ({"b", "a"}, [1 2]).keys);
show ("chain keys{1}", 1, @() containers.Map ({"b", "a"}, [1 2]).keys (){1});
show ("chain len", 1, @() containers.Map ({"b", "a"}, [1 2]).length ());
m = containers.Map ();
show ("empty", 1, @() m.keys ());
show ("empty v", 1, @() m.values ());
show ("empty c", 1, @() m.Count);
disp (class (m));
disp (m.KeyType);
disp (m.ValueType);
disp (isobject (m));
disp (size (m));
disp (numel (m));
disp (length (m));
disp (isempty (m));
disp (ndims (m));
disp (m)
m
m("x") = 1;
m("b") = [1 2 3];
m("abc") = "text";
m
disp (m)
show ("get", 1, @() m("b"));
show ("get miss", 1, @() m("zz"));
show ("get num", 1, @() m(1));
show ("get 2", 1, @() m("x", "b"));
show ("get none", 1, @() m());
show ("get brace", 1, @() m{"x"});
show ("get cell", 1, @() m({"x"}));
show ("idx chain", 1, @() m("b")(2));
show ("idx chain end", 1, @() m("b")(end));
show ("get colon", 1, @() m(:));
show ("keys", 1, @keys, m);
show ("values", 1, @values, m);
show ("isKey", 1, @isKey, m, "x");
show ("isKey cell", 1, @isKey, m, {"x", "q", 1});
show ("isKey num", 1, @isKey, m, 1);
show ("isKey {}", 1, @isKey, m, {});
show ("isKey cellmat", 1, @isKey, m, {"x"; "b"});
show ("values sel", 1, @values, m, {"x", "abc"});
show ("values miss", 1, @values, m, {"x", "q"});
show ("values notcell", 1, @values, m, "x");
show ("values num", 1, @values, m, {1});
show ("values {}", 1, @values, m, {});
show ("values col", 1, @values, m, {"x"; "b"});
m2 = m;
m2("new") = 5;
disp (m.Count);
m3 = m.remove ("new");
disp (m.Count);
disp (m3.Count);
show ("rem miss", 1, @() m.remove ("nope"));
show ("rem num", 1, @() m.remove (3));
show ("rem cell miss", 1, @() m.remove ({"x", "nope"}));
disp (m.Count);
remove (m, {"x", "b"});
disp (m.keys ());
show ("rem none", 1, @() m.remove ());
n = containers.Map ("KeyType", "double", "ValueType", "any");
n(3) = "c";
n(1) = "a";
n(2.5) = {1};
n
show ("n keys", 1, @() n.keys ());
show ("n values", 1, @() n.values ());
show ("n(3)", 1, @() n(3));
show ("n(7)", 1, @() n(7));
show ("n a", 1, @() n("a"));
show ("n(1.5)", 1, @() n(1.5));
show ("n [1 2]", 1, @() n([1 2]));
show ("n iskey", 1, @() n.isKey (3));
show ("n iskey v", 1, @() n.isKey ([1 3]));
show ("n iskey c", 1, @() n.isKey ({1, 3, 9, "a"}));
show ("n iskey s", 1, @() n.isKey ("a"));
show ("n vals", 1, @() n.values ({1, 3}));
show ("n vals miss", 1, @() n.values ({1, 33}));
show ("n rem", 1, @() n.remove (77));
show ("n remstr", 1, @() n.remove ("a"));
show ("n NaN", 1, @() n(NaN));
show ("n true", 1, @() n(true));
show ("n int", 1, @() n(int8 (3)));
show ("n vals s", 1, @() n.values ({"a"}));
kt = {"char", "double", "single", "int8", "uint8", "int16", "uint16", "int32", "uint32", "int64", "uint64", "logical", "foo", "any"};
for k = 1:numel (kt) try, q = containers.Map ("KeyType", kt{k}, "ValueType", "any"); printf ("%s: %s %s\n", kt{k}, q.KeyType, q.ValueType); if (k > 1) q(1) = 5; q(2) = 6; pr ("k", q.keys ()); end, catch e, printf ("%s <%s> %s\n", kt{k}, e.identifier, e.message); end, end
vt = {"any", "char", "logical", "double", "single", "int8", "uint8", "int32", "foo", "cell", "struct"};
for k = 1:numel (vt) try, q = containers.Map ("KeyType", "char", "ValueType", vt{k}); printf ("%s: %s %s\n", vt{k}, q.KeyType, q.ValueType); try, q("a") = 5; pr ("v", q("a")); catch e, disp (e.message); end, try, q("b") = "str"; pr ("v", q("b")); catch e, disp (e.message); end, try, q("c") = [1 2]; pr ("v", q("c")); catch e, disp (e.message); end, try, q("d") = true; pr ("v", q("d")); catch e, disp (e.message); end, pr ("vals", q.values ()); catch e, printf ("%s <%s> %s\n", vt{k}, e.identifier, e.message); end, end
c = {
  {"a", 1}
  {{"a", "b"}, {1, "x"}}
  {{"a", "b"}, [1 2]}
  {{"a", "b"}, {1, 2}, "UniformValues", true}
  {{"a", "b"}, {1, 2}, "UniformValues", false}
  {{"a", "b"}, {"x", "y"}}
  {{"a", "b"}, {1, 2}}
  {[1 2 3], {"a", "b", "c"}}
  {[1 2 3], [4 5 6]}
  {{1, 2}, {3, 4}}
  {5, "x"}
  {5, 6}
  {"a", "b"}
  {{"a", "b"}, 1}
  {{"a", 1}, {1, 2}}
  {{"a"}, {1, 2}}
  {"KeyType", "char"}
  {"KeyType", "double"}
  {"ValueType", "any"}
  {"UniformValues", false}
  {{"a", "a"}, {1, 2}}
  {[1 1 2], {1, 2, 3}}
  {{}, {}}
  {{"a", "b"}}
  {int8([1 2]), {1, 2}}
  {single([1 2]), {1, 2}}
  {{int8(1), 2}, {1, 2}}
  {true, 1}
  {{"a";"b"}, {1;2}}
  {["ab";"cd"], {1, 2}}
  {{"a", "b"}, {true, false}}
  {{"a", "b"}, {int8(1), int8(2)}}
  {{"a", "b"}, {[1 2], [3 4]}}
  {{"a", "b"}, {1, true}}
  {{"a", "b"}, {single(1), 2}}
  {{"a", ""}, {1, 2}}
  {"", 1}
  {{1, 2, 3}, "abc"}
  {{"a", "b"}, {1, 2}, "foo", true}
  {{"a", "b"}, {1, "x"}, "UniformValues", true}
  {{"a"}, 1}
  {{"a"}, {1}}
  {"a", {1}}
  {"a", {1, 2}}
  {"a", [1 2]}
  {5, [1 2]}
  {{1, 2}, [5 6]}
  {{[1 2], 3}, {1, 2}}
  {struct("x", 1), 1}
  {@sin, 1}
  {1i, 1}
  {[], []}
  {[], {}}
  {NaN, 1}
  {{"b", "a", "c"}, {1, {2}, "z"}}
  {{"a", "b"}, struct("q", {1, 2})}
  {"KeyType", "char", "ValueType", "double"}
  {"ValueType", "double", "KeyType", "char"}
  {"keytype", "double", "valuetype", "any"}
  {"KeyType", "char", "ValueType", "any", "UniformValues", false}
  {"KeyType", 5, "ValueType", "any"}
  {[3 1 2], {"c", "a", "b"}}
  {{"a", "b"}, {"x", 1}, "uniformvalues", false}
  {{"a","b"},{1,2},"UniformValues"}
  {"UniformValues", true}
  {{"B", "a", "A", "b"}, {1, 2, 3, 4}}
  {[0 -0], {1, 2}}
  {{int8(1), int8(2)}, {1, 2}}
  {{single(1), 2}, {1, 2}}
  {{int8(1), int16(2)}, {1, 2}}
  {{true, false}, {1, 2}}
  {"a", containers.Map()}
  {{"a", "b"}, {"x", ["y";"z"]}}
  {[1 2;3 4], {1 2;3 4}}
  {{"a", "b"}, {{}, {}}}
  {{'x'}, {[]}}
  {{'x', 'y'}, {[], []}}
};
for k = 1:numel (c) try, q = containers.Map (c{k}{:}); printf ("%d: %s %s %d\n", k, q.KeyType, q.ValueType, q.Count); pr ("  k", q.keys ()); pr ("  v", q.values ()); catch e, printf ("%d error <%s>: %s\n", k, e.identifier, e.message); end, end
