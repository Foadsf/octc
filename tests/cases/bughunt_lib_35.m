% C35: meshgrid/ndgrid keep the imaginary part
[X, Y] = meshgrid([1+1i 2], [3 4]);
assert(imag(X(1, 1)) == 1);
assert(X(1, 2) == 2);
assert(Y(2, 1) == 4);
[X2, Y2] = ndgrid([1+1i 2], [3 4]);
assert(imag(X2(1, 1)) == 1);
assert(X2(2, 1) == 2);
assert(Y2(1, 2) == 4);
disp('ok bughunt_lib_35')
