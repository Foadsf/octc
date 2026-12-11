% C56: svd residual is small (non-convergence would now warn, not pass silently)
A = [1 2; 3 4; 5 6];
[U, S, V] = svd(A);
assert(max(max(abs(A - U * S * V'))) < 1e-12);
[U2, S2, V2] = svd([2 0; 0 1; 1 1]);
assert(max(max(abs([2 0; 0 1; 1 1] - U2 * S2 * V2'))) < 1e-12);
disp('ok bughunt_lib_56')
