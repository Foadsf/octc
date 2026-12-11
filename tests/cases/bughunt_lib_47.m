% eig of complex 1x1/2x2; non-finite input errors in Octave
e = eig([1+1i 0; 0 1]);
assert(abs(e(1) - (1+1i)) < 1e-12 && abs(e(2) - 1) < 1e-12);
ok = false; try; eig([Inf 0; 0 1]); catch; ok = true; end; assert(ok);
A = [1+1i 2; 0 3-1i];
[V, D] = eig(A);
assert(max(max(abs(A * V - V * D))) < 1e-12);
assert(abs(norm(V(:, 1)) - 1) < 1e-12 && abs(norm(V(:, 2)) - 1) < 1e-12);
assert(abs(eig([5+2i]) - (5+2i)) < 1e-12);
[V2, D2] = eig([1i 0; 0 1i]);
assert(abs(V2(1, 1) * V2(2, 2) - V2(1, 2) * V2(2, 1)) > 0.5);
disp('ok bughunt_lib_47')
