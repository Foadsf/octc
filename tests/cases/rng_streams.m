% Reproducible random streams must match GNU Octave bit for bit.
rand('state', 42);
printf('%.17g\n', rand(1, 5));
printf('%.17g\n', rand(2, 2));
randn('state', 42);
printf('%.17g\n', randn(1, 8));
rand('twister', [1 2 3]);
printf('%.17g\n', rand(1, 3));
rand('state', 2.4); a = rand; rand('state', 2); b = rand;
printf('%d\n', a == b);
rand('state', 0); a = rand; rand('state', -5); b = rand;
printf('%d\n', a == b);
% interleaving rand and randn keeps separate streams
rand('state', 7); randn('state', 7);
x = [rand, randn, rand, randn];
printf('%.17g\n', x);
% state round trip
rand('state', 11); rand(1, 700); s = rand('state'); r1 = rand(1, 3);
rand('state', s); r2 = rand(1, 3);
printf('%d %d %s\n', isequal(r1, r2), numel(s), class(s));
% single precision
rand('state', 5); printf('%.9g\n', rand(1, 3, 'single'));
randn('state', 5); printf('%.9g\n', randn(1, 3, 'single'));
% randi and randperm draw from rand's stream
rand('state', 3);
disp(randi(10, 1, 12));
disp(randi([-5 5], 2, 4));
disp(randperm(9));
disp(randperm(20, 3));
% exponential
rande('state', 9); printf('%.17g\n', rande(1, 4));
% legacy generators
rand('seed', 1); printf('%.17g\n', rand(1, 6));
randn('seed', 1); printf('%.17g\n', randn(1, 10));
rande('seed', 3); printf('%.17g\n', rande(1, 4));
rand('seed', 42); disp(randi(100, 1, 8));
rand('seed', 0.123); printf('%.17g\n', rand(2, 2));
% bulk statistics on a long normal stream hit ziggurat tails
randn('state', 1); z = randn(1, 200000);
printf('%.17g %.17g %.17g\n', sum(z), max(z), min(z));
randn('seed', 2); z = randn(1, 50000);
printf('%.17g %.17g\n', sum(z), max(abs(z)));
