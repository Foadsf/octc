% disp with an output argument returns the text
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
s.a = 1;
s.b = "x";
t = {
  5
  pi
  [1 2;3 4]
  [1.5 2]
  1:3
  0:0.5:2
  "abc"
  ["ab";"cd"]
  ""
  []
  zeros(0,3)
  {}
  {1, "a"}
  {}
  s
  [s s]
  true
  [true false]
  int8(5)
  int8([1 2;3 4])
  1+2i
  [1+2i 3]
  NaN
  [NaN 1]
  Inf
  single(1.5)
  @sin
  @(x) x + 1
  sparse([1 0;0 2])
  ones(2,2,2)
  eye(3)
  1e10
  [1 1e6]
  1e-5
  -5
  struct()
  cell(2,2)
  rand(2,0)
  'a'
  "a\nb"
  1:30
  uint8(200)
  {[1 2;3 4]}
  {{1}}
  zeros(3,0)
  NA
  -0
};
for k = 1:numel (t) x = disp (t{k}); pr (sprintf ("%d", k), x); end
format long;
x = disp (pi);
pr ("long", x);
format short;
x = disp (pi);
pr ("short", x);
x = [disp(1) disp(2)];
pr ("cat", x);
pr ("strtrim", strtrim (disp (pi)));
show ("none", 1, @disp);
show ("two", 1, @disp, 1, 2);
show ("three", 1, @disp, 1, 2, 3);
y = evalc ("disp (5)");
pr ("evalc", y);
y = evalc ("z = disp (5);");
pr ("evalc2", y);
printf ("%s", disp ([1 2 3]));
f = @() disp (4);
q = f ();
pr ("anon", q);
f ();
c = cellfun (@disp, {1, "a"}, "UniformOutput", false);
pr ("cf", c);
if (disp (0)) disp ("yes"); end
pr ("num", numel (disp ("héllo")));
