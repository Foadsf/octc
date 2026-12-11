% fft of an empty input applies N along dim 1 by default (Octave);
% ifft round-trips a real signal
assert(isequal(size(fft([], 2)), [2 0]));
assert(isequal(size(fft([], 2, 1)), [2 0]));
assert(isequal(size(fft([], 2, 2)), [0 2]));
assert(isreal(ifft(fft([1 2 3]))));
assert(max(abs(ifft(fft([1 2 3])) - [1 2 3])) < 1e-12);
disp('ok bughunt_lib_55')
