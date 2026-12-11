[t, y] = ode45(@(t, y) -1, [0 2], 0.5, odeset('NonNegative', 1));
assert(abs(y(end) - 0.1) < 1e-6);
disp('ok bughunt_num_72');
