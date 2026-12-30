% iqr, cov, detrend: classes, empty input, NaN, dimensions, messages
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
  if (ischar (x))
    printf ("%s char [%s]: '%s'\n", label, num2str (size (x)), x);
    return;
  end
  kind = class (x);
  if (issparse (x)) kind = ["sparse " kind]; end
  printf ("%s %s [%s]:", label, kind, num2str (size (x)));
  x = full (x);
  digits = "%.9g";
  if (isfloat (x))
    unit = 1e-9;
    if (isa (x, "single")) unit = 1e-3; digits = "%.5g"; end
    x = round (x / unit) * unit + 0;
  end
  printf ([" " digits], real (x));
  if (! isreal (x))
    printf (" + i*");
    printf ([" " digits], imag (x));
  end
  printf ("\n");
end
A3 = reshape ([1 2 4 8 3 9 27 5 7 11 13 2 1 0 5 6 3 8 9 4 2 2 7 1], [2 3 4]);
calls = {
  "none", {}
  "[]", {[]}
  "1x0", {zeros(1,0)}
  "0x1", {zeros(0,1)}
  "0x3", {zeros(0,3)}
  "3x0", {zeros(3,0)}
  "s[]", {single([])}
  "5", {5}
  "s5", {single(5)}
  "i5", {int8(5)}
  "true", {true}
  "abc", {"abc"}
  "{1}", {{1}}
  "struct", {struct()}
  "NaN", {NaN}
  "Inf", {Inf}
  "row", {[1 2 4 9]}
  "col", {[1;2;4;9]}
  "M", {[1 2;3 5;9 4]}
  "sM", {single([1 2;3 5;9 4])}
  "i8M", {int8([1 2;3 5;9 4])}
  "u8", {uint8([1 200 250 255])}
  "i8sat", {int8([100 101 -100])}
  "log", {[true false true true]}
  "rowNaN", {[1 NaN 3 4]}
  "MNaN", {[1 2;NaN 5;9 4]}
  "rowInf", {[1 Inf 3]}
  "cplx", {[1+2i 3 4-1i]}
  "A3", {A3}
  "sA3", {single(A3)}
  "A3,1", {A3, 1}
  "A3,2", {A3, 2}
  "A3,3", {A3, 3}
  "A3,4", {A3, 4}
  "const", {[3 3 3]}
  "M,2", {[1 2;3 5;9 4], 2}
  "M,3", {[1 2;3 5;9 4], 3}
  "M,0", {[1 2;3 5;9 4], 0}
  "M,1.5", {[1 2;3 5;9 4], 1.5}
  "M,-1", {[1 2;3 5;9 4], -1}
  "M,[]", {[1 2;3 5;9 4], []}
  "M,a", {[1 2;3 5;9 4], "a"}
  "M,[1 2]", {[1 2;3 5;9 4], [1 2]}
  "M,0,2", {[1 2;3 5;9 4], 0, 2}
  "M,1,2", {[1 2;3 5;9 4], 1, 2}
  "M,[],2", {[1 2;3 5;9 4], [], 2}
  "M,1,1", {[1 2;3 5;9 4], 1, 1}
  "M,2,1", {[1 2;3 5;9 4], 2, 1}
  "A3,0,3", {A3, 0, 3}
  "A3,1,3", {A3, 1, 3}
  "M,0,0", {[1 2;3 5;9 4], 0, 0}
  "M,0,1.5", {[1 2;3 5;9 4], 0, 1.5}
  "sparse", {sparse([1 0 3;0 2 5])}
  "1x1x4", {ones(1,1,4)}
  "1x1x4b", {reshape([1 5 2 8],1,1,4)}
  "0x3x2", {zeros(0,3,2)}
};
for k = 1:rows (calls)
  if (any (strcmp (calls{k, 1}, {"cplx"}))) continue; end
  show (["iqr (" calls{k, 1} ")"], 1, @iqr, calls{k, 2}{:});
end
for k = 1:rows (calls)
  show (["cov (" calls{k, 1} ")"], 1, @cov, calls{k, 2}{:});
end
for k = 1:rows (calls)
  show (["detrend (" calls{k, 1} ")"], 1, @detrend, calls{k, 2}{:});
end
N3 = A3; N3([3 10]) = NaN;
M = [1 2;3 5;9 4];
Mn = [1 2;NaN 5;9 4];
show ("iqr all", 2, @iqr, A3, "all");
show ("iqr vd", 2, @iqr, A3, [1 3]);
show ("iqr vd32", 2, @iqr, A3, [3 2]);
show ("iqr q", 2, @iqr, M);
show ("iqr q2", 2, @iqr, M, 2);
show ("iqr qs", 2, @iqr, single (M));
show ("iqr qi", 2, @iqr, int8 (M));
show ("iqr row", 2, @iqr, [1 2 4 9]);
show ("iqr [] q", 2, @iqr, []);
show ("iqr s[] q", 2, @iqr, single ([]));
show ("iqr nan", 2, @iqr, N3, 2);
show ("iqr allnan", 2, @iqr, [NaN NaN]);
show ("iqr dup", 2, @iqr, A3, [1 1]);
show ("iqr [1 5]", 2, @iqr, A3, [1 5]);
show ("iqr dim4", 2, @iqr, A3, 4);
show ("iqr Inf", 2, @iqr, [Inf Inf 1 2]);
show ("iqr Infall", 2, @iqr, [Inf Inf Inf]);
show ("iqr -Inf", 2, @iqr, [-Inf 1 Inf]);
show ("iqr 3d", 2, @iqr, A3);
show ("iqr s5 q", 2, @iqr, single (5));
show ("iqr s vec", 2, @iqr, single ([1 2 4 9]));
show ("iqr ALL", 1, @iqr, M, "ALL");
show ("iqr {}", 1, @iqr, M, {1});
show ("iqr 0x3 2", 2, @iqr, zeros (0, 3), 2);
show ("iqr [] 1", 2, @iqr, [], 1);
show ("iqr s dim", 2, @iqr, single ([1 2 4 9]), 2);
show ("iqr s col", 2, @iqr, single ([1;2;4;9]), 1);
show ("iqr vd4", 2, @iqr, A3, [1 2 3]);
show ("iqr n5", 2, @iqr, [3 1 7 4 9 12 5]);
show ("iqr M all", 2, @iqr, single (M), "all");
show ("iqr M vd", 2, @iqr, single (M), [1 2]);
show ("iqr true dim", 1, @iqr, M, true);
show ("iqr NaN dim", 1, @iqr, M, NaN);
show ("iqr row dim1", 2, @iqr, [1 2 4 9], 1);
show ("iqr row dim2", 2, @iqr, [1 2 4 9], 2);
show ("m9", 1, @iqr, [1 2;3 4], [1 0]);
show ("m13", 2, @iqr, zeros (1, 0));
show ("m14", 2, @iqr, zeros (0, 3));
show ("m15", 2, @iqr, zeros (3, 0));
show ("cov xy", 1, @cov, [1 2 3 4], [2 4 1 9]);
show ("cov xy col", 1, @cov, [1;2;3;4], [2 4 1 9]);
show ("cov xy M", 1, @cov, M, [1 2;0 5;7 7]);
show ("cov xy opt1", 1, @cov, [1 2 3 4], [2 4 1 9], 1);
show ("cov opt1", 1, @cov, M, 1);
show ("cov s opt1", 1, @cov, single (M), 1);
show ("cov s d", 1, @cov, single ([1 2 3]), [2 4 1]);
show ("cov omitrows", 1, @cov, Mn, "omitrows");
show ("cov partial", 1, @cov, Mn, "partialrows");
show ("cov include", 1, @cov, Mn, "includenan");
show ("cov 0 omitrows", 1, @cov, Mn, 0, "omitrows");
show ("cov 1 partial", 1, @cov, [Mn;4 NaN;2 2], 1, "partialrows");
show ("cov xy omit", 1, @cov, [1 NaN 3 4], [2 4 1 9], "omitrows");
show ("cov xy part", 1, @cov, [1 NaN 3 4], [2 4 1 NaN], 0, "partialrows");
show ("cov xy opt2", 1, @cov, [1 2 3], [1 2 4], 2);
show ("cov xy len", 1, @cov, [1 2 3], [1 2]);
show ("cov y cell", 1, @cov, [1 2 3], {1});
show ("cov y abc", 1, @cov, [1 2 3], "abc");
show ("cov 5 6", 1, @cov, 5, 6);
show ("cov 5 1", 1, @cov, 5, 1);
show ("cov 5 0", 1, @cov, 5, 0);
show ("cov cplx M", 1, @cov, [1 2i;3 4;5 1]);
show ("cov cplx xy", 1, @cov, [1 2i 3], [1 1i 4]);
show ("cov y 3d", 1, @cov, 1:24, A3);
show ("cov log y", 1, @cov, [true false true], [1 2 3]);
show ("cov i8 y", 1, @cov, [1 2 3], int8 ([1 2 4]));
show ("cov 5args", 1, @cov, 1:3, 1:3, 0, "omitrows", 3);
show ("cov order", 1, @cov, 1:3, "omitrows", 0);
show ("cov Inf", 1, @cov, [1 2;Inf 5;9 4]);
show ("cov [] []", 1, @cov, [], []);
show ("cov omit all", 1, @cov, [NaN 1;2 NaN], "omitrows");
show ("cov 1x3 M opt1", 1, @cov, [1 2 3], 1);
show ("cov logopt", 1, @cov, M, true);
show ("cov wide", 1, @cov, [1 2 3;4 5 9]);
show ("cov xy s1", 1, @cov, [1 2 3], [2 4 1], single (1));
show ("cov omitnan", 1, @cov, Mn, "omitnan");
show ("cov OMIT", 1, @cov, Mn, "OmitRows");
show ("cov xy opt a", 1, @cov, [1 2 3], [1 2 4], "a");
show ("cov single row", 1, @cov, [1 2 3], [5 5 5]);
show ("cov 1x2 0", 1, @cov, [1 2], 0);
show ("cov M rowpart", 1, @cov, [1 NaN;NaN 2], "partialrows");
show ("cov sp xy", 1, @cov, sparse ([1 0 2]), [1 2 3]);
show ("cov 0x3 1", 1, @cov, zeros (0, 3), 1);
show ("cov []1", 1, @cov, [], 1);
show ("detrend const", 1, @detrend, M, "constant");
show ("detrend linear", 1, @detrend, M, "linear");
show ("detrend Lin", 1, @detrend, M, "Linear");
show ("detrend xyz", 1, @detrend, M, "foo");
show ("detrend 2", 1, @detrend, [1 4 9 16 26], 2);
show ("detrend s0", 1, @detrend, single ([1 2 6]), 0);
show ("detrend row0", 1, @detrend, [1 2 6], 0);
show ("detrend 1x3", 1, @detrend, [1 2 6], 1);
show ("detrend \"\"", 1, @detrend, M, "");
