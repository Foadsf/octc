% typeinfo: the names of the internal types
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
x = 1;
r = 1:3;
rf = 0:0.1:1;
s.a = 1;
ss = [s s];
g = @sin;
c = {1};
t = {
  x
  [1 2]
  r
  single(1)
  single([1 2])
  1i
  [1i 2]
  single(1i)
  single([1i 2])
  true
  [true false]
  "a"
  'a'
  ["a";"b"]
  c
  s
  ss
  g
  @(x) x
  int8(1)
  int8([1 2])
  uint8(1)
  uint8([1 2])
  int16(1)
  int16([1 2])
  uint16(1)
  uint16([1 2])
  int32(1)
  int32([1 2])
  uint32(1)
  uint32([1 2])
  int64(1)
  int64([1 2])
  uint64(1)
  uint64([1 2])
  {}
  zeros(0,3)
  sparse([1 0])
  sparse([true false])
  sparse([1 0])
  struct("a", {})
  eye(3)
  ones(2,2,2)
  int8([])
  single([])
  true(0,0)
  rf
  1:0
  eye(2)+0
  eye(1)
  eye(2,3)
  sparse(1)
  r+1
  r*2
  -r
  r'
  cell(0,3)
  r(1:2)
  NaN
  NA
  Inf
  5:5
  complex(1,0)
  complex([1 2],0)
  {[]}
};
for k = 1:numel (t) printf ("%d: %s\n", k, typeinfo (t{k})); end
disp (typeinfo (1:3));
disp (typeinfo (1:0));
disp (typeinfo ([1 2 3]));
disp (typeinfo (0:0.1:1));
disp (typeinfo (eye (3)));
disp (typeinfo ((1:3)+1));
disp (typeinfo ((1:3)'));
disp (typeinfo (-(1:3)));
disp (typeinfo ([1:3]));
disp (typeinfo (2*(1:3)));
disp (typeinfo (stdout));
disp (typeinfo (@sin));
disp (typeinfo ([]));
disp (typeinfo (zeros (0, 0)));
disp (typeinfo (''));
disp (typeinfo (""));
disp (typeinfo (eye (3) + 1));
disp (typeinfo (single (1:3)));
disp (typeinfo (1:1));
disp (typeinfo (int8 (1):int8 (3)));
r2 = 1:3;
r2(2) = 5;
disp (typeinfo (r2));
d = eye (3);
d(1, 2) = 4;
disp (typeinfo (d));
[q, w, p] = lu (magic (3));
[u, sv, v] = svd (magic (3));
a = [];
disp (typeinfo (a));
a = zeros (3);
a(:, 1) = [];
disp (typeinfo (a));
disp (typeinfo (eye (3) \ ones (3)));
disp (size (typeinfo ()));
q = typeinfo ();
disp (class (q));
printf ("%s\n", q{:});
show ("ti 2", 1, @typeinfo, 1, 2);
ti = typeinfo (1:3);
printf ("%d\n", is_dq_string (ti));
disp (typeinfo ([eye(2)]));
disp (typeinfo ([1:3]));
r = 1:3;
disp (typeinfo (r(:)'));
disp (typeinfo (double (r)));
disp (typeinfo (r(1:2)));
disp (typeinfo (r(:, :)));
disp (typeinfo (full (r)));
disp (typeinfo (abs (r)));
disp (typeinfo (real (r)));
disp (typeinfo (reshape (r, 1, 3)));
disp (typeinfo (+r));
disp (typeinfo (single (1):3));
q = {1:3};
disp (typeinfo (q{1}));
s = struct ("a", 1:3);
disp (typeinfo (s.a));
disp (typeinfo (0:-1:-3));
disp (typeinfo (r.'));
disp (typeinfo (sort (r)));
disp (typeinfo (squeeze (r)));
r(end+1) = 7;
disp (typeinfo (r));
disp (typeinfo (-(1:3)));
