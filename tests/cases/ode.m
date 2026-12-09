o = odeset('RelTol', 1e-4, 'AbsTol', 1e-6);
disp(odeget(o, 'RelTol'))
disp(odeget(o, 'AbsTol'))
disp(isempty(odeget(o, 'MaxStep')))
disp(odeget(o, 'MaxStep', 5))
o
h = hamming(5)
h = hanning(5)
h = hamming(6)
f = @(t, y) -2*y;
[t, y] = ode45(f, [0 1], 1);
printf('%d\n', numel(t));
printf('%.10f\n', t(end), y(end));
printf('%.10f\n', t(1:5));
printf('%.10f\n', y(1:5));
[t, y] = ode23(f, [0 1], 1);
printf('%d\n', numel(t));
printf('%.10f\n', t(1:4));
printf('%.10f\n', y(end));
[t, y] = ode45(@(t, y) [y(2); -y(1)], [0 0.5 1 2], [1; 0]);
printf('%.8f %.8f\n', [t y]');
sol = ode45(f, [0 1], 1);
printf('%d\n', numel(sol.x));
disp(sol.solver)
[t, y] = ode45(f, [0 1], 1, odeset('Refine', 1));
printf('%d\n', numel(t));
x = lsode(@(x, t) -2*x, 1, [0 0.5 1]);
printf('%.5f\n', x);
[x, istate, msg] = lsode(@(x, t) [x(2); -x(1)], [1; 0], linspace(0, 2, 5));
printf('%.5f %.5f\n', x');
disp(istate)
disp(msg)
lsode_options('relative tolerance')
lsode_options('relative tolerance', 1e-10);
lsode_options('relative tolerance')
[t, y] = ode15s(@(t, y) -100*(y - cos(t)), [0 1], 0);
printf('%.3f\n', y(end));

