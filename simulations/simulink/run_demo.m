function result = run_demo()
% Illustrative independent ambient-light changes in three zones.
ambient = [0.2 0.2 0.6 0.6; 0.6 0.6 0.2 0.2; 0.2 0.2 0.7 0.7];
mode = [2; 2; 1]; % AUTO, AUTO, MANUAL
manual = [0.4; 0.4; 0.55];
target = [0.75; 0.75; 0.75];
result = run_simulation(ambient,mode,manual,target,true);
end
