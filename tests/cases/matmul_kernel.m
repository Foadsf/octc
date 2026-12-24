% Matrix products and solves large enough for the packed kernel, its edges, and special values.
1;
% Sums of small integers are exact, so these values do not depend on the kernel's rounding.
function A = imat (m, n, s)
  A = mod ((1:m)' * (3:n+2) + s * (1:m)' + (1:n), 17) - 8;
end
function r = refsum (A, B)
  r = zeros (rows (A), columns (B));
  for l = 1:columns (A)
    r += A(:,l) .* B(l,:);
  end
end
bad = 0; n = 0;
for m = [1 2 3 4 7 11 12 13 23 24 25 49 65]
  for c = [1 3 4 5 8 9 17]
    for k = [1 2 4 5 16 33]
      A = imat (m, k, 2); B = imat (k, c, 5);
      bad += ! isequal (A * B, refsum (A, B)); n++;
    end
  end
end
printf ("%d products, %d wrong\n", n, bad);
s = [600 9 40; 200 31 33; 9 700 21; 30 40 1000; 50 45 500; 1 3 2000; 520 1 70; 193 25 385];
for q = 1:rows (s)
  A = imat (s(q,1), s(q,3), 1); B = imat (s(q,3), s(q,2), 4);
  C = A * B;
  printf ("%dx%dx%d: %d %d %d\n", s(q,:), isequal (C, refsum (A, B)), sum (C(:)), max (abs (C(:))));
end
% symmetric product, transposes, complex
A = imat (90, 70, 3);
S = A' * A; disp (issymmetric (S)); disp (isequal (S, refsum (A', A)))
Z = A(1:40,1:30) + 1i * A(41:80,31:60); W = A(1:30,1:25) - 2i * A(31:60,1:25);
P = Z * W; disp (isequal (real (P), real (Z) * real (W) - imag (Z) * imag (W)))
disp (isequal (imag (P), real (Z) * imag (W) + imag (Z) * real (W)))
disp (isequal ((Z * W)', W' * Z')); disp (isequal (Z * real (W), real (Z) * real (W) + 1i * (imag (Z) * real (W))))
% empty, single, Inf and NaN
disp (size (zeros (0, 40) * zeros (40, 30))); disp (isequal (zeros (30, 0) * zeros (0, 20), zeros (30, 20)))
x = single (A(1:30,1:30)) * A(1:30,1:30); disp (class (x)); disp (isequal (double (x), refsum (A(1:30,1:30), A(1:30,1:30))))
A = ones (30); B = ones (30); A(5,7) = Inf; B(9,11) = NaN; C = A * B;
disp ([sum(isinf (C(:))), sum(isnan (C(:))), C(1,1)])
A(5,7) = 1; A(5,8) = -Inf; A(5,7) = Inf; B(9,11) = 1; C = A * B; disp (all (isnan (C(5,:)))); disp (sum (isnan (C(:))))
% solve, inverse, determinant and LU at sizes around the block limits
for n = [2 5 15 16 17 31 32 33 64 100 150]
  A = imat (n, n, 7) / 8 + n * eye (n); X = imat (n, 6, 2);
  A = A([2:n 1],:);
  [L, U, P] = lu (A);
  t = 1e-13 * n;
  printf ("n=%d: %d %d %d %d %d\n", n, norm (A \ (A * X) - X, "fro") < t * norm (X, "fro"), ...
          norm (inv (A) * A - eye (n), "fro") < t, norm (P * A - L * U, "fro") < t * norm (A, "fro"), ...
          abs (det (A / n) / prod (diag (U) / n) * det (P) - 1) < t, norm (X' / A' - (A \ X)', "fro") < t);
end
A = imat (40, 40, 1); A(:,40) = 2 * A(:,1); disp (rank (A) < 40); [L, U, P] = lu (A(:,1:25)); disp ([size(L), size(U)])
A = (imat (60, 60, 3) + 1i * imat (60, 60, 9)) / 8 + 30 * eye (60); X = A(:,1:3); disp (norm (A \ X - eye (60)(:,1:3), "fro") < 1e-12)