% toeplitz keeps the imaginary part; 1-arg form: first row is c,
% first column below the diagonal is conj(c) (Octave convention)
t = toeplitz([1+1i 2]);
assert(t(1, 1) == 1+1i);
assert(t(1, 2) == 2);
assert(t(2, 1) == 2);
assert(t(2, 2) == 1+1i);
t2 = toeplitz([1+1i 2+1i]);
assert(t2(1, 2) == 2+1i);
assert(t2(2, 1) == 2-1i);
disp('ok bughunt_lib_34')
