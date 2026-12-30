% center, zscore, bounds: classes, empty input, NaN, dimensions, messages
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
  show (["center (" calls{k, 1} ")"], 1, @center, calls{k, 2}{:});
end
for k = 1:rows (calls)
  show (["zscore (" calls{k, 1} ")"], 3, @zscore, calls{k, 2}{:});
end
for k = 1:rows (calls)
  show (["bounds (" calls{k, 1} ")"], 2, @bounds, calls{k, 2}{:});
end
N3 = A3; N3([3 10]) = NaN;
M = [1 2;3 5;9 4];
Mn = [1 2;NaN 5;9 4];
show ("center all", 1, @center, A3, "all");
show ("center vd", 1, @center, A3, [1 3]);
show ("center omit", 1, @center, N3, "omitnan");
show ("center 2omit", 1, @center, N3, 2, "omitnan");
show ("center incl", 1, @center, N3, "includenan");
show ("center all omit", 1, @center, N3, "all", "omitnan");
show ("center bad", 1, @center, M, 1, "foo");
show ("center omit 2", 1, @center, M, "omitnan", 2);
show ("center 4", 1, @center, M, 1, "omitnan", 3);
show ("center i8 all", 1, @center, int8 ([1 2;3 9]), "all");
show ("center u8 omit", 1, @center, uint8 ([1 2;3 9]), "omitnan");
show ("center []2", 1, @center, [], 0);
show ("center OMIT", 1, @center, N3, "OMITNAN");
show ("center i64", 1, @center, int64 ([2^53 2^53+2 5]));
show ("center {}", 1, @center, M, {1});
show ("center s dim", 1, @center, single (M), 2);
show ("m2", 1, @center, [1 2;3 4], [1 1]);
show ("m3", 1, @center, [1 2;3 4], [1 0]);
show ("m5", 1, @center, int8 ([]));
show ("m17", 1, @center, [1 2;3 4], "ALL");
show ("m22", 1, @center, [1 2;3 4], true);
show ("zscore all", 3, @zscore, A3, 0, "all");
show ("zscore vd", 3, @zscore, A3, 1, [1 3]);
show ("zscore omit", 3, @zscore, N3, "omitnan");
show ("zscore 0 omit", 3, @zscore, N3, 0, "omitnan");
show ("zscore 0 2 omit", 3, @zscore, N3, 0, 2, "omitnan");
show ("zscore incl", 3, @zscore, N3, [], "includenan");
show ("zscore bad", 3, @zscore, M, 0, 1, "foo");
show ("zscore 5", 1, @zscore, M, 0, 1, "omitnan", 3);
show ("zscore true opt", 1, @zscore, M, true);
show ("zscore dim3", 3, @zscore, M, 0, 3);
show ("zscore i32 all", 3, @zscore, int32 (M), 0, "all");
show ("zscore a", 1, @zscore, M, 0, "a");
show ("zscore [] 0 1", 3, @zscore, [], 0, 1);
show ("zscore const col", 3, @zscore, [1 2;1 3]);
show ("zscore b", 3, @zscore, [0.1 0.1 0.1]);
show ("zscore i5 s", 3, @zscore, int8 ([1 1 1]));
show ("m4", 1, @zscore, [1 2;3 4], 0, [1 1]);
show ("m12", 1, @zscore, [1 2;3 4], 0, {1});
show ("m19", 1, @zscore, [1 2;3 4], 0, "ALL");
show ("bounds all", 2, @bounds, A3, "all");
show ("bounds vd", 2, @bounds, A3, [1 3]);
show ("bounds incl", 2, @bounds, N3, "includenan");
show ("bounds omit", 2, @bounds, N3, "omitnan");
show ("bounds 2incl", 2, @bounds, N3, 2, "includenan");
show ("bounds all incl", 2, @bounds, N3, "all", "includenan");
show ("bounds bad", 2, @bounds, M, 1, "foo");
show ("bounds 4", 2, @bounds, M, 1, "omitnan", 1);
show ("bounds i8 all", 2, @bounds, int8 (M), "all");
show ("bounds allnan", 2, @bounds, [NaN NaN;1 2], 2);
show ("bounds 1out", 1, @bounds, [3 1 2]);
show ("m8", 1, @bounds, [1 2;3 4], [1 1]);
show ("m18", 1, @bounds, [1 2;3 4], "ALL");
show ("m20", 2, @bounds, [1 2;3 4], int8 (2));
