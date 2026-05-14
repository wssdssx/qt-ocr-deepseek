CREATE DATABASE IF NOT EXISTS ocr_ai_db DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE ocr_ai_db;

CREATE TABLE IF NOT EXISTS users (
    id INT PRIMARY KEY AUTO_INCREMENT,
    username VARCHAR(64) NOT NULL UNIQUE,
    password_hash VARCHAR(128) NOT NULL,
    avatar_path VARCHAR(512) DEFAULT NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    last_login_at DATETIME DEFAULT NULL
);

CREATE TABLE IF NOT EXISTS ocr_records (
    id INT PRIMARY KEY AUTO_INCREMENT,
    user_id INT NOT NULL,
    username VARCHAR(64) NOT NULL,
    original_img_path VARCHAR(512) NOT NULL,
    processed_img_path VARCHAR(512) DEFAULT NULL,
    ocr_text LONGTEXT NOT NULL,
    corrected_text LONGTEXT DEFAULT NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    CONSTRAINT fk_ocr_user FOREIGN KEY (user_id) REFERENCES users(id),
    INDEX idx_ocr_user_time (user_id, create_time)
);

CREATE TABLE IF NOT EXISTS ai_analysis (
    id INT PRIMARY KEY AUTO_INCREMENT,
    ocr_id INT NOT NULL,
    user_id INT NOT NULL,
    analysis_type VARCHAR(32) NOT NULL DEFAULT 'general',
    prompt_text LONGTEXT DEFAULT NULL,
    analyze_text LONGTEXT NOT NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    CONSTRAINT fk_ai_ocr FOREIGN KEY (ocr_id) REFERENCES ocr_records(id),
    CONSTRAINT fk_ai_user FOREIGN KEY (user_id) REFERENCES users(id),
    INDEX idx_ai_ocr_type (ocr_id, analysis_type)
);

CREATE TABLE IF NOT EXISTS system_logs (
    id INT PRIMARY KEY AUTO_INCREMENT,
    user_id INT DEFAULT NULL,
    username VARCHAR(64) DEFAULT NULL,
    log_type VARCHAR(32) NOT NULL,
    content LONGTEXT NOT NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    CONSTRAINT fk_log_user FOREIGN KEY (user_id) REFERENCES users(id),
    INDEX idx_log_user_time (user_id, create_time)
);
