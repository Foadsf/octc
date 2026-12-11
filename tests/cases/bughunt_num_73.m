[t, y] = ode45(@(t, y) [-y(1); -y(2)], [0 1], [1; 1], odeset('Mass', [2 0; 0 1]));
assert(abs(y(end, 1) - exp(-1)) < 1e-4);
assert(abs(y(end, 2) - exp(-1)) < 1e-4);
[t, y] = ode45(@(t, y) [-y(1); -y(2)], [0 1], [1; 1], odeset('Mass', @(t, y) [2 0; 0 1]));
assert(abs(y(end, 1) - exp(-0.5)) < 1e-4);
disp('ok bughunt_num_73');
