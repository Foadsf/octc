X = [1 2 3; 4 5 6];
Y = ifft2(fft2(X), 3, 5);
assert(isequal(size(Y), [3 5]));
assert(any(any(imag(Y) ~= 0)));
Z = ifftn(fftn(X), [3 5]);
assert(isequal(size(Z), [3 5]));
assert(any(any(imag(Z) ~= 0)));
disp('ok bughunt_num_68');
