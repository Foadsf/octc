% roots of complex-coefficient polynomials (degree <= 2), order-free
r = roots([1 1i 1]);
assert(min(abs(r - 0.6180339887i)) < 1e-9);
assert(min(abs(r + 1.6180339887i)) < 1e-9);
assert(abs(roots([1+1i 2])(1) - (-1+1i)) < 1e-12);
assert(max(abs(sort(roots([1 -5 6])) - [2; 3])) < 1e-12);
disp('ok bughunt_lib_50')
