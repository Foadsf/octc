x = [1 2; 3 4];
assert(isequal(fftshift(x, 100), x));
assert(isequal(ifftshift(x, 100), x));
assert(isequal(fftshift(x, 1), [3 4; 1 2]));
disp('ok bughunt_num_63');
