% svd, pinv, null, orth, rank, cond and norm: residuals, orthogonality, order, and the signs of U and V.
1;
function r = u (n, m, s)
  r = zeros (n, m); x = s;
  for q = 1:n*m
    x = mod (x * 16807, 2147483647); y = x; x = mod (x * 16807, 2147483647);
    r(q) = (y + x / 2147483647) / 2147483647 - 0.5;
  end
end
function chk (name, A, signs)
  [m, n] = size (A); k = min (m, n); nA = max (norm (A, "fro"), realmin);
  [U, S, V] = svd (A); [Ue, Se, Ve] = svd (A, "econ"); sv = svd (A); t = 1e-15 * 20 * sqrt (max (m, n));
  sc = 1; if nA > 1e150 || nA < 1e-150; sc = 2 ^ round (log2 (nA)); end
  B = A / sc; T = S / sc; nB = norm (B, "fro"); if nB == 0; nB = 1; end
  ok = [norm(U * T * V' - B, "fro") <= t * nB * 3, norm(U' * U - eye (m), "fro") <= t * k * 2 + t, norm(V' * V - eye (n), "fro") <= t * k * 2 + t, ...
        norm(Ue * (Se / sc) * Ve' - B, "fro") <= t * nB * 3, max(abs (diag (S)(1:k) - sv)) <= t * sv(1), all(diff (sv) <= 0), all(sv >= 0), ...
        isequal(size (U), [m m]) && isequal(size (S), [m n]) && isequal(size (Ve), [n k])];
  printf ("%-16s %s", name, sprintf ("%d", ok));
  if signs; h = 0; z = [U(:); V(:); Ue(:); Ve(:)] > 0; for q = 1:numel (z); h = mod (h * 31 + z(q) + 1, 1e9+7); end; printf ("  signs %d", h); end
  printf ("\n");
end
for d = [1 1; 2 1; 1 2; 2 2; 3 3; 5 5; 8 8; 13 13; 31 31; 32 32; 33 33; 40 40; 65 65; 100 100; 3 2; 2 3; 4 3; 3 4; 5 3; 3 5; 30 20; 20 30; 40 24; 24 40; 70 50; 50 70; 100 7; 7 100; 90 33; 33 90; 1 9; 9 1; 150 100]'
  chk (sprintf ("rand %dx%d", d), u (d(1), d(2), d(1) * 100 + d(2) + 1), true);
end
A = u (30, 30, 5);
chk ("rank 5", A(:,1:5) * A(1:5,:), false); chk ("zeros", zeros (6, 4), false); chk ("zeros wide", zeros (3, 40), false); chk ("eye", eye (20), false); chk ("ones", ones (12, 9), false);
chk ("diag", diag ([3 -1 2 0 5]), false); chk ("tiny", A * 1e-200, true); chk ("huge", A * 1e200, true); chk ("denormal", A * 1e-310, false);
chk ("graded", diag (10 .^ (0:-1:-29)) * A, false); chk ("graded cols", A * diag (10 .^ (0:-1:-29)), false); chk ("hilb", hilb (12), false); chk ("kahan", triu (-0.9 * ones (40), 1) + eye (40), false);
chk ("bidiag", diag (1:25) + diag (ones (24, 1), 1), false); chk ("dup cols", [A(:,1:10) A(:,1:10)], false); chk ("orth", qr (A), false); chk ("zero col", [A(:,1:4) zeros(30,1) A(:,5:9)], false);
printf ("%.10e\n", svd (hilb (6))(1:4)); printf ("%.12g %.12g %.12g\n", cond (A), norm (A), norm (A + 1i * A'));
printf ("%d %d\n", rank (A(:,1:5) * A(1:5,:)), rank (magic (4))); N = null (A(1:12,:)); disp ([size(N), norm(A(1:12,:) * N) < 1e-13, norm(N' * N - eye (18)) < 1e-13]); disp (null ([1 2 3; 4 5 6])); disp (null ([1 1 1 1])); disp (orth ([1 2; 2 4; 3 6]));
P = pinv (A(:,1:12)); disp ([norm(P * A(:,1:12) - eye (12)) < 1e-13, norm(pinv (A(1:12,:)) * A(1:12,:) * N) < 1e-12]); x = A(:,1:12) \ A(:,13:14); disp (norm (A(:,1:12)' * (A(:,1:12) * x - A(:,13:14))) < 1e-13);
disp (norm (single (A(1:9,1:9)) - single (A(1:9,1:9)), 2)); [q, w, e] = svd (single (A(1:9,1:6))); disp ({class(q), class(w), size(w)}); disp (size (svd (zeros (0, 3)))); [q, w, e] = svd (zeros (3, 0)); disp ([size(q) size(w) size(e)])
