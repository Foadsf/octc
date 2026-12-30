% meansq, sumsq, skewness, kurtosis: classes, empty input, NaN, dimensions, messages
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
  show (["meansq (" calls{k, 1} ")"], 1, @meansq, calls{k, 2}{:});
end
for k = 1:rows (calls)
  show (["skewness (" calls{k, 1} ")"], 1, @skewness, calls{k, 2}{:});
end
for k = 1:rows (calls)
  show (["kurtosis (" calls{k, 1} ")"], 1, @kurtosis, calls{k, 2}{:});
end
N3 = A3; N3([3 10]) = NaN;
M = [1 2;3 5;9 4];
Mn = [1 2;NaN 5;9 4];
show ("meansq all", 1, @meansq, A3, "all");
show ("meansq vd", 1, @meansq, A3, [1 3]);
show ("meansq vd32", 1, @meansq, A3, [3 2]);
show ("meansq omit", 1, @meansq, N3, "omitnan");
show ("meansq 2omit", 1, @meansq, N3, 2, "omitnan");
show ("meansq all omit", 1, @meansq, N3, "all", "omitnan");
show ("meansq incl", 1, @meansq, N3, "includenan");
show ("meansq vd dup", 1, @meansq, A3, [1 1]);
show ("meansq allnan", 1, @meansq, [NaN NaN], "omitnan");
show ("meansq bad3", 1, @meansq, M, 1, "foo");
show ("meansq omit first", 1, @meansq, N3, "omitnan", 2);
show ("meansq [1 5]", 1, @meansq, A3, [1 5]);
show ("meansq 4args", 1, @meansq, A3, 1, "omitnan", 3);
show ("meansq cs", 1, @meansq, single ([1+2i 3]));
show ("meansq OMIT", 1, @meansq, N3, "OmitNaN");
show ("meansq spomit", 1, @meansq, sparse ([1 0;NaN 3]), "omitnan");
show ("meansq empty dim", 1, @meansq, zeros (0, 3), 2);
show ("meansq empty all", 1, @meansq, zeros (0, 3), "all");
show ("meansq [] 1", 1, @meansq, [], 1);
show ("meansq [] 2", 1, @meansq, [], 2);
show ("meansq i32 omit", 1, @meansq, int32 ([100000 2]), "omitnan");
show ("m7", 1, @meansq, [1 2;3 4], [1 0]);
show ("m23", 1, @sumsq, [1 2;3 4], "omitnan", "native");
show ("m24", 1, @sumsq, single ([1 2;3 4]), "double");
show ("m25", 1, @sumsq, int8 ([1 2;30 4]), "native");
show ("m26", 1, @sumsq, [true true], "native");
show ("m27", 1, @sumsq, int8 ([1 2;30 4]), 2, "native", "omitnan");
show ("m28", 1, @sumsq, "ab");
show ("m29", 1, @sumsq, {1});
show ("m30", 1, @sumsq, single ([1 2]), "extra");
show ("m31", 1, @sumsq, [1 2;3 4], 3);
show ("m32", 1, @sumsq, single ([1 2;3 4]), 1, "double");
show ("m33", 1, @sumsq, [1 2], [0 1]);
show ("m34", 1, @sumsq, int8([1 2]), "double");
show ("skew all", 1, @skewness, A3, 1, "all");
show ("skew vd", 1, @skewness, A3, 0, [1 3]);
show ("skew vd23", 1, @skewness, A3, [], [2 3]);
show ("skew a", 1, @skewness, M, 1, "a");
show ("skew true", 1, @skewness, M, true);
show ("skew 4", 1, @skewness, M, 1, 1, 1);
show ("skew dim3", 1, @skewness, M, 1, 3);
show ("skew n2 0", 1, @skewness, [1 5], 0);
show ("skew n3 0", 1, @skewness, [1 2 5], 0);
show ("skew nan all", 1, @skewness, N3, 0, "all");
show ("skew nan", 1, @skewness, N3, 0, 2);
show ("skew [] 1 1", 1, @skewness, [], 1, 1);
show ("skew [] 1 2", 1, @skewness, [], 1, 2);
show ("skew big", 1, @skewness, [1 1 1 50 2 3], 0);
show ("skew allnan", 1, @skewness, [NaN NaN]);
show ("skew Inf2", 1, @skewness, [1 Inf 2;3 4 7]);
show ("skew s0", 1, @skewness, single ([1 2 5 9]), 0);
show ("skew flag Inf", 1, @skewness, M, NaN);
show ("skew []flag", 1, @skewness, M, [], []);
show ("skew s flag", 1, @skewness, M, single (0));
show ("skew vdup", 1, @skewness, A3, 1, [1 1]);
show ("skew eps", 1, @skewness, [0.1 0.1 0.1]);
show ("skew cplx M", 1, @skewness, [1 2i;3 4;5 1]);
show ("skew 0x3 2", 1, @skewness, zeros (0, 3), 1, 2);
show ("skew 0x3 all", 1, @skewness, zeros (0, 3), 1, "all");
show ("m6", 1, @skewness, [1 2;3 4], 1, [1 0]);
show ("m16", 1, @skewness, [1 2;3 4], 1, "ALL");
show ("m21", 1, @skewness, [1 2;3 4], 1, single (2));
show ("kurt all", 1, @kurtosis, A3, 1, "all");
show ("kurt vd", 1, @kurtosis, A3, 0, [1 3]);
show ("kurt vd23", 1, @kurtosis, A3, [], [2 3]);
show ("kurt a", 1, @kurtosis, M, 1, "a");
show ("kurt n3 0", 1, @kurtosis, [1 2 5], 0);
show ("kurt n4 0", 1, @kurtosis, [1 2 5 7], 0);
show ("kurt nan all", 1, @kurtosis, N3, 0, "all");
show ("kurt nan", 1, @kurtosis, N3, 0, 2);
show ("kurt big", 1, @kurtosis, [1 1 1 50 2 3], 0);
show ("kurt s0", 1, @kurtosis, single ([1 2 5 9 1]), 0);
show ("kurt 4", 1, @kurtosis, M, 1, 1, 1);
show ("kurt nan4", 1, @kurtosis, [1 2 NaN 5 7 9], 0);
show ("kurt Inf2", 1, @kurtosis, [1 Inf 2;3 4 7]);
show ("kurt []2", 1, @kurtosis, [], 1, 2);
show ("kurt []flag", 1, @kurtosis, M, [], []);
