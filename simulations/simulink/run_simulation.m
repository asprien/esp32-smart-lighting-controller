function result = run_simulation(ambient,mode,manual,target,makePlots)
% Run one reproducible scenario. Inputs are 3-element vectors or 3xN series.
if nargin < 5, makePlots = true; end
root = fileparts(mfilename('fullpath'));
name = 'three_zone_lighting';
if ~isfile(fullfile(root,[name '.slx'])), build_model(); end
if ~bdIsLoaded(name), load_system(fullfile(root,[name '.slx'])); end
input = Simulink.SimulationInput(name);
input = input.setModelParameter('StopTime','4');
labels = {'ambient','mode','manual','target'};
values = {ambient,mode,manual,target};
for j=1:4
    data = values{j};
    if isvector(data), data = repmat(data(:),1,4); end
    assert(size(data,1)==3 && size(data,2)==4, ...
        'Each input must be a 3-vector or a 3x4 matrix.');
    for k=1:3
        % A short gap around t=2 makes the disturbance a true step.
        signal = [0 data(k,1); 1.9999 data(k,2); 2 data(k,3); 4 data(k,4)];
        input = input.setVariable(sprintf('%s%d',labels{j},k),signal);
    end
end
raw = sim(input);
result.time = raw.command1.Time;
outputs = {'command','angle','power','sensor','voltage'};
for j=1:numel(outputs)
    matrix = zeros(numel(result.time),3);
    for k=1:3
        series = raw.get(sprintf('%s%d',outputs{j},k));
        matrix(:,k) = series.Data(:);
    end
    result.(outputs{j}) = matrix;
end
if makePlots
    destination = fullfile(root,'sonuclar');
    if ~isfolder(destination), mkdir(destination); end
    step = max(1,round(0.02/(result.time(2)-result.time(1))));
    selected = 1:step:numel(result.time);
    tableOut = table(result.time(selected),result.command(selected,1), ...
        result.command(selected,2),result.command(selected,3), ...
        result.angle(selected,1),result.angle(selected,2),result.angle(selected,3), ...
        result.power(selected,1),result.power(selected,2),result.power(selected,3), ...
        'VariableNames',{'time_s','command_1','command_2','command_3', ...
        'angle_1_deg','angle_2_deg','angle_3_deg','power_1_w','power_2_w','power_3_w'});
    writetable(tableOut,fullfile(destination,'scenario_results.csv'));
    fig = figure('Visible','off','Color','w');
    subplot(3,1,1); plot(result.time,result.command); grid on; ylabel('RMS command'); legend('Zone 1','Zone 2','Zone 3');
    subplot(3,1,2); plot(result.time,result.angle); grid on; ylabel('Phase angle (deg)');
    subplot(3,1,3); plot(result.time,result.power); grid on; ylabel('Ideal power (W)'); xlabel('Time (s)');
    set(findall(fig,'Type','axes'),'Color','w','XColor','k','YColor','k');
    exportgraphics(fig,fullfile(destination,'three_zone_response.png'),'Resolution',150);
    close(fig);
end
end
