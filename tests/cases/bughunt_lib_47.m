% C47: eig of complex 1x1/2x2 and of non-finite input
e = eig([1+1i 0; 0 1]);
assert(abs(e(1) - (1+1i)) < 1e-12 && abs(e(2) - 1) < 1e-12);
assert(all(isnan(eig([Inf 0; 0 1]))));
A = [1+1i 2; 0 3-1i];
[V, D] = eig(A);
assert(max(max(abs(A * V - V * D))) < 1e-12);
assert(abs(norm(V(:, 1)) - 1) < 1e-12 && abs(norm(V(:, 2)) - 1) < 1e-12);
assert(abs(eig([5+2i]) - (5+2i)) < 1e-12);
disp('ok bughunt_lib_47')
