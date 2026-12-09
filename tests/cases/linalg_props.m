% rcond by matrix type (triangular, symmetric positive, general), symmetry predicates, isdefinite
A = [4 1 2; 1 5 3; 2 3 6];
B = [1 2; 3 4];
C = [1 2+1i; 2-1i 3];
U = triu (magic (4)) + eye (4);
L = tril (magic (4)) + eye (4);
H = hilb (6);
S = [2 -1 0 0; -1 2 -1 0; 0 -1 2 -1; 0 0 -1 2];
R = [1 2 3; 4 5 6; 7 8 10];
printf ("%.15g\n", rcond (A), rcond (B), rcond (U), rcond (L), rcond (S), rcond (R), rcond ([4 -2 1; 3 6 -4; 2 1 8]), rcond (eye (3)), rcond (diag ([1 1e-3 5])));
printf ("%.6g\n", rcond (H));
printf ("%g\n", rcond ([]), rcond (0), rcond (5), rcond (Inf), rcond (NaN), rcond ([1 2; 2 4]), rcond ([1 Inf; 2 3]));
try, rcond ([1 2 3]), catch e, disp (e.message), end
disp ([issymmetric(A), issymmetric(B), issymmetric(C), ishermitian(C), issymmetric([]), issymmetric(5), issymmetric([1 2 3])])
disp ([issymmetric(A + 1e-10*triu(ones(3),1), 1e-8), issymmetric([0 1; -1 0], "skew"), ishermitian([0 1i; 1i 0], "skew"), issymmetric("ab"), issymmetric(true(2)), issymmetric(["ab";"ba"])])
disp ([isdefinite(A), isdefinite(-A), isdefinite(B), isdefinite(S), isdefinite(zeros(2)), isdefinite(C), isdefinite([1 2; 2 1])])
disp (class (issymmetric (A)))
disp ([isdefinite([1 2 3]), isdefinite({1}), isdefinite(A, 100), ishermitian(struct())])
try, issymmetric ({1}), catch e, disp (e.message), end
try, issymmetric (A, -1), catch e, disp (e.message), end
try, issymmetric (A, "foo"), catch e, disp (e.message), end
try, isdefinite ([2 1; 1 2], -1), catch e, disp (e.message), end
disp ([issymmetric(int8([1 2;2 1])), ishermitian(C, 0), issymmetric([NaN 1;1 NaN]), issymmetric(zeros(0,3))])
disp (isdefinite (int8 ([2 1; 1 2])))
% the estimate feeds the singular-matrix warning of mldivide
x = [1 2; 2 4.000000000000001] \ [1; 2];
disp (size (x))
% complex Hermitian Cholesky
[R, p] = chol ([2 1i; -1i 2]);
printf ("%.15g %.15g\n", [real(R(:)) imag(R(:))]'); disp (p)
[R, p] = chol ([1 2+1i; 2-1i 3]); disp (p); disp (size (R))
R = chol ([4 1-2i 0; 1+2i 6 1i; 0 -1i 3], "lower");
printf ("%.15g %.15g\n", [real(R(:)) imag(R(:))]');
