1;
% bughunt_s01 - power is left-associative in Octave: 2^3^2 == (2^3)^2 (S1)
disp(2^3^2)
disp(2^2^3)
disp(-2^2)
printf("%.3f\n", 2^-3)
disp(2^2^2)
