// MQTT Client và Data Management
class WSNGateway {
    constructor() {
        this.client = null;
        this.isConnected = false;
        this.lastMessageTime = null;
        this.chart = null;
        this.chartData = {
            labels: [],
            soil: [],
            soil2: []
        };
        
        this.initializeElements();
        this.setupEventListeners();
        this.initializeChart();
        this.loadConfig();
    }

    initializeElements() {
        // Form elements
        this.hostInput = document.getElementById('host');
        this.portInput = document.getElementById('port');
        this.pathInput = document.getElementById('path');
        this.clientIdInput = document.getElementById('clientId');
        this.usernameInput = document.getElementById('username');
        this.passwordInput = document.getElementById('password');
        
        // Buttons
        this.saveBtn = document.getElementById('saveBtn');
        this.connectBtn = document.getElementById('connectBtn');
        this.disconnectBtn = document.getElementById('disconnectBtn');
        this.togglePasswordBtn = document.getElementById('togglePassword');
        this.clearChartBtn = document.getElementById('clearChartBtn');
        this.testConnectBtn = document.getElementById('testConnectBtn');
        this.resetBtn = document.getElementById('resetBtn');
        
        // Status elements
        this.statusDot = document.getElementById('statusDot');
        this.statusText = document.getElementById('statusText');
        this.onlineBadge = document.getElementById('onlineBadge');
        this.lastMessageAge = document.getElementById('lastMessageAge');
        this.staleDataBadge = document.getElementById('staleDataBadge');
        
        // Data display elements
        this.soilValue = document.getElementById('soilValue');
        this.soilBadge = document.getElementById('soilBadge');
        this.soil2Value = document.getElementById('soil2Value');
        this.soil2Badge = document.getElementById('soil2Badge');
        
        // Log container
        this.logContainer = document.getElementById('logContainer');
    }

    setupEventListeners() {
        this.saveBtn.addEventListener('click', () => this.saveConfig());
        this.connectBtn.addEventListener('click', () => this.connect());
        this.disconnectBtn.addEventListener('click', () => this.disconnect());
        this.togglePasswordBtn.addEventListener('click', () => this.togglePassword());
        this.clearChartBtn.addEventListener('click', () => this.clearChart());
        this.testConnectBtn.addEventListener('click', () => this.testConnect());
        this.resetBtn.addEventListener('click', () => this.resetConfig());
        
        // Auto-generate client ID
        this.clientIdInput.addEventListener('focus', () => {
            if (!this.clientIdInput.value) {
                this.clientIdInput.value = 'wsn_client_' + Math.random().toString(36).substr(2, 9);
            }
        });
    }

    initializeChart() {
        const ctx = document.getElementById('soilChart').getContext('2d');
        this.chart = new Chart(ctx, {
            type: 'line',
            data: {
                labels: this.chartData.labels,
                datasets: [{
                    label: 'Độ ẩm đất 1 (%)',
                    data: this.chartData.soil,
                    borderColor: 'rgb(75, 192, 192)',
                    backgroundColor: 'rgba(75, 192, 192, 0.2)',
                    tension: 0.1
                }, {
                    label: 'Độ ẩm đất 2 (%)',
                    data: this.chartData.soil2,
                    borderColor: 'rgb(255, 99, 132)',
                    backgroundColor: 'rgba(255, 99, 132, 0.2)',
                    tension: 0.1
                }]
            },
            options: {
                responsive: true,
                maintainAspectRatio: false,
                scales: {
                    y: {
                        beginAtZero: true,
                        max: 100
                    }
                },
                plugins: {
                    legend: {
                        position: 'top',
                    }
                }
            }
        });
    }

    loadConfig() {
        const config = JSON.parse(localStorage.getItem('wsn_config') || '{}');
        this.hostInput.value = config.host || 'd3885640cb7a4dc789b9e0215fcfaa4b.s1.eu.hivemq.cloud';
        this.portInput.value = '8884';
        this.pathInput.value = config.path || '/mqtt';
        this.clientIdInput.value = 'wsn_client_' + Date.now() + '_' + Math.random().toString(36).substr(2, 5);
        this.usernameInput.value = config.username || 'liengiabao';
        this.passwordInput.value = config.password || '';
    }

    saveConfig() {
        const config = {
            host: this.hostInput.value,
            port: this.portInput.value,
            path: this.pathInput.value,
            clientId: this.clientIdInput.value,
            username: this.usernameInput.value,
            password: this.passwordInput.value,
        };
        localStorage.setItem('wsn_config', JSON.stringify(config));
        this.log('Cấu hình đã được lưu', 'success');
    }

    async connect() {
        try {
            // Validate required fields
            if (!this.passwordInput.value.trim()) {
                this.log('Vui lòng nhập password!', 'error');
                return;
            }

            // Sử dụng URL string thay vì options object để tránh lỗi parse
            const url = `wss://${this.hostInput.value}:${this.portInput.value}${this.pathInput.value}`;
            const options = {
                clientId: this.clientIdInput.value || 'wsn_client_' + Date.now() + '_' + Math.random().toString(36).substr(2, 5),
                username: this.usernameInput.value,
                password: this.passwordInput.value,
                protocolVersion: 4,
                clean: true,
                reconnectPeriod: 0,
                connectTimeout: 10000,
                rejectUnauthorized: false
            };

            this.log(`🔗 Đang kết nối đến ${url}...`);
            this.log(`📋 Cấu hình: Username=${options.username}, Password=${options.password ? '***' : 'EMPTY'}, ClientID=${options.clientId}`, 'info');
            this.updateStatus('connecting', 'Connecting...');
            
            this.client = mqtt.connect(url, options);
            
            this.client.on('connect', () => {
                this.isConnected = true;
                this.updateStatus('connected', 'Connected');
                this.log('Đã kết nối thành công!', 'success');
                this.subscribeToTopics();
                this.updateButtonStates();
            });

            this.client.on('error', (error) => {
                this.log(`❌ Lỗi kết nối: ${error.message}`, 'error');
                this.log(`Chi tiết lỗi: ${JSON.stringify(error)}`, 'error');
                this.log(`Mã lỗi: ${error.code}`, 'error');
                this.updateStatus('disconnected', 'Connection Error');
                this.isConnected = false;
                this.updateButtonStates();
            });

            this.client.on('close', () => {
                this.isConnected = false;
                this.updateStatus('disconnected', 'Disconnected');
                this.log('⚠️ Đã ngắt kết nối', 'warning');
                this.log('Có thể do: 1) Client ID trùng, 2) Username/Password sai, 3) HiveMQ Cloud từ chối', 'info');
                this.updateButtonStates();
            });

            this.client.on('message', (topic, message) => {
                this.handleMessage(topic, message);
            });

        } catch (error) {
            this.log(`Lỗi: ${error.message}`, 'error');
        }
    }

    subscribeToTopics() {
        const topics = [
            'wsn/tbht/+/state',  // Subscribe tất cả node (n1, n2, n3, ...)
            'wsn/tbht/+/online'  // Subscribe online status của tất cả node
        ];

        topics.forEach(topic => {
            this.client.subscribe(topic, (err) => {
                if (err) {
                    this.log(`Lỗi subscribe topic ${topic}: ${err.message}`, 'error');
                } else {
                    this.log(`✅ Đã subscribe topic: ${topic}`, 'success');
                }
            });
        });
    }

    handleMessage(topic, message) {
        try {
            const messageStr = message.toString();
            this.log(`📨 Nhận tin nhắn từ ${topic}: ${messageStr}`);
            
            // Xử lý state message từ các node
            if (topic.includes('/state')) {
                this.handleStateMessage(messageStr, topic);
            } 
            // Xử lý online message từ các node
            else if (topic.includes('/online')) {
                this.handleOnlineMessage(messageStr, topic);
            }
        } catch (error) {
            this.log(`Lỗi xử lý message: ${error.message}`, 'error');
        }
    }

    handleStateMessage(messageStr, topic) {
        try {
            // Parse JSON message
            const data = JSON.parse(messageStr);
            
            // Xác định node từ topic (n1, n2, n3, ...)
            const nodeId = topic.split('/')[2]; // wsn/tbht/n1/state -> n1
            
            // Node gửi key ngắn: s=soil, r=relay, m=mode, st=state, d=duration, lo=low, hi=high
            // Hỗ trợ cả key cũ (soil) và key mới (s) để tương thích
            const soilValue = data.s !== undefined ? data.s : data.soil;
            
            this.log(`📊 Dữ liệu từ ${nodeId}: soil=${soilValue}%`, 'info');
            
            // Cập nhật dữ liệu theo node
            if (nodeId === 'n1') {
                this.updateMetric('soil', soilValue, '%');
            } else if (nodeId === 'n2') {
                this.updateMetric('soil2', soilValue, '%');
            }
            
            // Cập nhật biểu đồ với dữ liệu hiện tại
            const soil1Value = document.getElementById('soilValue').textContent;
            const soil2Value = document.getElementById('soil2Value').textContent;
            
            if (soil1Value !== '--' && soil2Value !== '--') {
                this.updateChart(parseInt(soil1Value), parseInt(soil2Value));
            }
            
            // Update last message time
            this.lastMessageTime = new Date();
            this.updateLastMessageAge();
            
            this.log(`✅ Dữ liệu từ ${nodeId} đã được cập nhật`, 'success');
            
        } catch (error) {
            this.log(`Lỗi parse JSON state message: ${error.message}`, 'error');
        }
    }

    handleOnlineMessage(messageStr, topic) {
        const isOnline = messageStr === 'online';
        const nodeId = topic.split('/')[2]; // wsn/tbht/n1/online -> n1
        
        this.onlineBadge.textContent = isOnline ? 'ONLINE' : 'OFFLINE';
        this.onlineBadge.className = `badge ${isOnline ? 'success' : 'danger'}`;
        this.log(`📡 ${nodeId} status: ${isOnline ? 'ONLINE' : 'OFFLINE'}`);
    }

    updateMetric(type, value, unit) {
        const valueElement = document.getElementById(`${type}Value`);
        const badgeElement = document.getElementById(`${type}Badge`);
        
        if (valueElement && badgeElement) {
            // For soil moisture, display value without unit in the main display
            if (type === 'soil') {
                valueElement.textContent = value;
            } else {
                valueElement.textContent = value + (unit ? ` ${unit}` : '');
            }
            
            // Update badge color based on value
            let badgeClass = 'default';
            if (type === 'soil') {
                badgeClass = value < 30 ? 'danger' : value < 50 ? 'warning' : 'success';
            } else if (type === 'level') {
                badgeClass = value < 20 ? 'danger' : value < 40 ? 'warning' : 'success';
            } else if (type === 'signal') {
                badgeClass = value < -80 ? 'danger' : value < -60 ? 'warning' : 'success';
            } else if (type === 'battery') {
                badgeClass = value < 3.3 ? 'danger' : value < 3.6 ? 'warning' : 'success';
            } else if (type === 'pump') {
                badgeClass = value === 'ON' ? 'success' : 'default';
            } else if (type === 'mode') {
                badgeClass = value === 'AUTO' ? 'success' : 'warning';
            }
            
            badgeElement.textContent = value + (unit ? ` ${unit}` : '');
            badgeElement.className = `badge ${badgeClass}`;
        }
    }

    updateChart(soil, soil2) {
        const now = new Date();
        const timeLabel = now.toLocaleTimeString();
        
        this.chartData.labels.push(timeLabel);
        this.chartData.soil.push(soil);
        this.chartData.soil2.push(soil2);
        
        // Keep only last 20 data points
        if (this.chartData.labels.length > 20) {
            this.chartData.labels.shift();
            this.chartData.soil.shift();
            this.chartData.soil2.shift();
        }
        
        this.chart.update();
    }

    updateLastMessageAge() {
        if (this.lastMessageTime) {
            const now = new Date();
            const age = Math.floor((now - this.lastMessageTime) / 1000);
            this.lastMessageAge.textContent = `${age}s ago`;
            
            // Show stale data warning if older than 30 seconds
            if (age > 30) {
                this.staleDataBadge.style.display = 'inline';
            } else {
                this.staleDataBadge.style.display = 'none';
            }
        }
    }


    disconnect() {
        if (this.client) {
            this.client.end();
            this.client = null;
        }
        this.isConnected = false;
        this.updateStatus('disconnected', 'Disconnected');
        this.updateButtonStates();
    }

    updateStatus(status, text) {
        this.statusDot.className = `status-dot ${status}`;
        this.statusText.textContent = text;
    }

    updateButtonStates() {
        const connected = this.isConnected;
        this.connectBtn.disabled = connected;
        this.disconnectBtn.disabled = !connected;
    }

    togglePassword() {
        const type = this.passwordInput.type === 'password' ? 'text' : 'password';
        this.passwordInput.type = type;
        this.togglePasswordBtn.textContent = type === 'password' ? '👁️' : '🙈';
    }

    clearChart() {
        this.chartData = {
            labels: [],
            soil: [],
            soil2: []
        };
        this.chart.update();
        this.log('Biểu đồ đã được xóa', 'info');
    }

    testConnect() {
        this.log('🔍 Đang test kết nối với broker công khai...', 'info');
        
        // Test with a public MQTT broker
        const testOptions = {
            host: 'broker.hivemq.com',
            port: 8000,
            path: '/mqtt',
            clientId: 'test_client_' + Date.now(),
            protocol: 'ws',
            keepalive: 60,
            clean: true,
            connectTimeout: 10000
        };

        this.log(`📡 Test kết nối đến ${testOptions.host}:${testOptions.port}...`, 'info');
        
        const testClient = mqtt.connect(testOptions);
        
        testClient.on('connect', () => {
            this.log('✅ Test kết nối thành công! Broker công khai hoạt động bình thường.', 'success');
            this.log('Vấn đề có thể do cấu hình HiveMQ Cloud hoặc password.', 'info');
            testClient.end();
        });

        testClient.on('error', (error) => {
            this.log(`❌ Test kết nối thất bại: ${error.message}`, 'error');
            this.log('Có thể do firewall, proxy hoặc cài đặt mạng.', 'warning');
        });

        testClient.on('close', () => {
            this.log('Test kết nối đã kết thúc.', 'info');
        });
    }

    resetConfig() {
        this.log('🔄 Đang reset cấu hình...', 'info');
        localStorage.removeItem('wsn_config');
        this.loadConfig();
        this.log('✅ Cấu hình đã được reset về mặc định!', 'success');
        this.log('Client ID mới: ' + this.clientIdInput.value, 'info');
    }


    log(message, type = 'info') {
        const timestamp = new Date().toLocaleTimeString();
        const logEntry = document.createElement('div');
        logEntry.className = `log-entry ${type}`;
        logEntry.textContent = `[${timestamp}] ${message}`;
        
        this.logContainer.appendChild(logEntry);
        this.logContainer.scrollTop = this.logContainer.scrollHeight;
        
        // Keep only last 100 log entries
        while (this.logContainer.children.length > 100) {
            this.logContainer.removeChild(this.logContainer.firstChild);
        }
    }
}

// Initialize the application when DOM is loaded
document.addEventListener('DOMContentLoaded', () => {
    window.wsnGateway = new WSNGateway();
    
    // Update last message age every second
    setInterval(() => {
        if (window.wsnGateway) {
            window.wsnGateway.updateLastMessageAge();
        }
    }, 1000);
});
