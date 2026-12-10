% C55: fft of an empty input applies N; ifft round-trips a real signal
assert(isequal(size(fft([], 2)), [0 2]));
assert(isequal(size(fft([], 2, 1)), [2 0]));
assert(isreal(ifft(fft([1 2 3]))));
assert(max(abs(ifft(fft([1 2 3])) - [1 2 3])) < 1e-12);
disp('ok bughunt_lib_55')
