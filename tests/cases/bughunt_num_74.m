[t, y] = ode15s(@(t, y) [-y(1); -y(2)], [0 1], [1; 1], odeset('Mass', @(t, y) [1 + y(1) 0; 0 1]));
assert(abs(y(end, 1) - 0.5671) < 1e-3);
assert(abs(y(end, 2) - exp(-1)) < 1e-3);
disp('ok bughunt_num_74');
